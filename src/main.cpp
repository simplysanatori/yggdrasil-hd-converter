#include "ds.h"
#include "engine.h"
#include "pc.h"
#include "png.h"
#include "recipes.h"
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <map>
#include <thread>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace fs = std::filesystem;

static const char* kUsage =
    "Yggdrasil HD Converter: makes an HD texture pack for Dragon Quest XI (3DS)\n"
    "from your own copies of the 3DS game and Dragon Quest XI S (PC, Steam).\n\n"
    "  yggdrasil-hd-converter --3ds \"<game>.3ds\" --out \"<folder>\"\n\n"
    "  --3ds FILE       the 3DS game, decrypted (.3ds, .cci or .cxi)\n"
    "  --out FOLDER     where the pack goes; must be empty or new\n"
    "  --pc FOLDER      the PC game's folder; found through Steam when left out\n"
    "  --overwrite      write into the folder even if it isn't empty\n"
    "  --threads N      how many threads to use\n"
    "  --only TEXT      only pictures whose hash or 3DS file name contains TEXT\n"
    "  --recipes FILE   use this recipe file instead of the built-in one\n";

// by file identity, so links and upper or lower case don't matter
static bool inside(fs::path p, const fs::path& folder) {
    std::error_code e;
    for (;; p = p.parent_path()) {
        if (fs::exists(p, e) && fs::equivalent(p, folder, e)) return true;
        if (p == p.parent_path()) return false;
    }
}
static fs::path real(const fs::path& p) { std::error_code e; fs::path q = fs::weakly_canonical(fs::absolute(p), e); return e ? fs::absolute(p) : q; }

static void save(const fs::path& p, const void* d, size_t n) {
    std::ofstream f(p, std::ios::binary);
    f.write(static_cast<const char*>(d), std::streamsize(n));
    f.close();
    if (!f) throw Error("The file " + p.u8string() + " can't be written. Is the disk full?");
}

struct DsPicture { std::string error; Image8 stored; int turn = 0; };

static int run(const std::vector<std::string>& args) {
    std::string ds, out, pc, only, recipeFile;
    bool overwrite = false;
    int threads = int(std::max(1u, std::thread::hardware_concurrency()));
    for (size_t i = 0; i < args.size(); i++) {
        const std::string& a = args[i];
        auto value = [&]() -> std::string { if (i + 1 >= args.size() || args[i + 1].empty()) throw Error(a + " needs a value."); return args[++i]; };
        if (a == "--3ds") ds = value();
        else if (a == "--out") out = value();
        else if (a == "--pc") pc = value();
        else if (a == "--only") only = value();
        else if (a == "--recipes") recipeFile = value();
        else if (a == "--overwrite") overwrite = true;
        else if (a == "--threads") { try { threads = std::stoi(value()); } catch (const std::logic_error&) { threads = 0; } if (threads < 1 || threads > 256) throw Error("--threads needs a number from 1 to 256."); }
        else if (a == "--help" || a == "-h") { std::fputs(kUsage, stdout); return 0; }
        else throw Error("Unknown option " + a + ". Use --help to see the options.");
    }
    if (ds.empty() || out.empty()) { std::fputs(kUsage, stderr); return 1; }

    std::string recipeText;
    if (recipeFile.empty()) recipeText = builtInRecipes();
    else {
        BigFile f(fs::u8path(recipeFile));
        if (!f.ok()) throw Error("The recipe file can't be opened.");
        Bytes b = f.read(0, f.size());
        recipeText.assign(b.begin(), b.end());
    }
    std::vector<Recipe> recipes = parseRecipes(recipeText);
    char hex[17];
    auto hashText = [&hex](uint64_t h) { std::snprintf(hex, sizeof hex, "%016llX", static_cast<unsigned long long>(h)); return std::string(hex); };
    if (!only.empty()) recipes.erase(std::remove_if(recipes.begin(), recipes.end(), [&](const Recipe& r) { return (hashText(r.hash) + " " + r.dsFile).find(only) == std::string::npos; }), recipes.end());
    if (recipes.empty()) throw Error("No picture matches.");

    // the folders, before anything is written
    fs::path pcFolder = pc.empty() ? findPcGame() : fs::u8path(pc);
    if (pcFolder.empty()) throw Error("Dragon Quest XI S wasn't found in your Steam libraries. Give its folder with --pc.");
    fs::path paks = pakFolder(pcFolder);
    if (paks.empty()) throw Error("Dragon Quest XI S isn't in " + pcFolder.u8string() + ". Give the folder that has \"Game\" in it.");
    std::error_code e;
    if (!fs::is_regular_file(fs::u8path(ds), e)) throw Error("The 3DS game file " + ds + " doesn't exist.");
    fs::path target = real(fs::u8path(out)), pcRoot = real(paks), dsFolder = real(fs::u8path(ds)).parent_path();
    if (pcRoot.filename() == "Paks" && pcRoot.parent_path().filename() == "Content") pcRoot = pcRoot.parent_path().parent_path().parent_path();
    if (inside(target, pcRoot) || inside(target, real(pcFolder))) throw Error("The output folder is inside the PC game. Pick another folder.");
    if (target == dsFolder) throw Error("The output folder is the 3DS game's own folder. Pick another folder.");
    if (fs::exists(target, e) && !fs::is_directory(target, e)) throw Error("The output is a file, not a folder.");
    if (fs::is_directory(target, e) && !overwrite) {
        fs::directory_iterator it(target, e);
        if (e) throw Error("The output folder can't be read.");
        if (it != fs::directory_iterator()) throw Error("The output folder isn't empty. Pick another one or add --overwrite.");
    }

    std::printf("PC game:  %s\n3DS game: %s\n", pcFolder.u8string().c_str(), ds.c_str());
    std::fflush(stdout);
    auto opened = [](const char* what, auto&& make) {
        try { return make(); }
        catch (const Error& x) {        // low-level messages start in lower case and don't say which game
            std::string m = x.what();
            throw Error(std::islower(static_cast<unsigned char>(m[0])) ? std::string(what) + " can't be read: " + m + "." : m);
        }
    };
    auto dsOpen = opened("The 3DS game", [&] { return std::make_unique<DsGame>(fs::u8path(ds)); });
    DsGame& dsGame = *dsOpen;
    std::unordered_set<std::string> wanted;
    for (auto& r : recipes) wanted.insert(r.pcAsset);
    auto pcOpen = opened("The PC game", [&] { return std::make_unique<PcGame>(paks, wanted); });
    PcGame& pcGame = *pcOpen;
    fs::create_directories(target, e);
    if (!fs::is_directory(target, e)) throw Error("The output folder can't be made.");

    // one job per 3DS file, then one per picture
    std::map<std::string, std::vector<size_t>> byFile;
    for (size_t i = 0; i < recipes.size(); i++) byFile[recipes[i].dsFile].push_back(i);
    std::vector<const std::pair<const std::string, std::vector<size_t>>*> files;
    for (auto& f : byFile) files.push_back(&f);
    std::vector<DsPicture> pics(recipes.size());
    std::atomic<bool> stop{false};
    std::string fatal;
    std::mutex lock;
    auto parallel = [&](size_t n, auto&& job) {
        std::atomic<size_t> next{0};
        std::vector<std::thread> t;
        for (int k = 0; k < threads; k++) t.emplace_back([&] {
            for (size_t i; !stop && (i = next++) < n;) try { job(i); }
                catch (const std::exception& x) { std::lock_guard<std::mutex> l(lock); fatal = x.what(); stop = true; }
        });
        for (auto& x : t) x.join();
        if (stop) { std::printf("\n"); throw Error(fatal); }
    };
    parallel(files.size(), [&](size_t i) {
        std::string error;
        Bytes d;
        std::vector<DsTexture> found;
        try { d = dsGame.read(files[i]->first); found = findTextures(d); } catch (const Error& x) { error = x.what(); }
        for (size_t k : files[i]->second) {
            const Recipe& r = recipes[k];
            if (!error.empty()) { pics[k].error = error; continue; }
            auto t = std::find_if(found.begin(), found.end(), [&](const DsTexture& q) { return q.hash == r.hash && q.format == r.format && q.w == r.w && q.h == r.h; });
            if (t == found.end()) { pics[k].error = "the 3DS picture is not the expected one"; continue; }
            pics[k].stored = decodeStored(d.data() + t->off, t->format, t->w, t->h);
            pics[k].turn = t->turn;
        }
    });
    std::atomic<size_t> done{0}, made{0};
    std::map<std::string, std::string> skipped;
    parallel(recipes.size(), [&](size_t i) {
        const Recipe& r = recipes[i];
        std::string error = pics[i].error;
        Bytes png;
        if (error.empty()) try {
            Image8 p = pcGame.texture(r.pcAsset);
            if (p.w != r.pcW || p.h != r.pcH) throw Error("the PC picture is not the expected one");
            png = encodePng(asStored(makePicture(r, p, upright(pics[i].stored, pics[i].turn)), pics[i].turn));
        } catch (const Error& x) { error = x.what(); }
        char name[96];
        std::snprintf(name, sizeof name, "tex1_%dx%d_%016llX_%d_mip0.png", r.w, r.h, static_cast<unsigned long long>(r.hash), r.format);
        if (error.empty()) { save(target / name, png.data(), png.size()); made++; }
        std::lock_guard<std::mutex> l(lock);
        if (!error.empty()) skipped[r.dsFile + " " + r.dsTexture + " (" + name + ")"] = error;
        size_t n = ++done;
        if (n % 50 == 0 || n == recipes.size()) { std::printf("\r%zu of %zu", n, recipes.size()); std::fflush(stdout); }
    });
    std::printf("\n");
    for (auto& s : skipped) std::printf("Skipped %s: %s\n", s.first.c_str(), s.second.c_str());
    if (!made) throw Error("No picture could be made. Is this the Japanese 3DS game, and the PC game from Steam?");
    const char* info =
        "{\n    \"author\": \"simplysanatori\",\n    \"version\": \"1.0\",\n"
        "    \"description\": \"Yggdrasil HD Converter: Dragon Quest XI (3DS) HD pictures made from your own copy of Dragon Quest XI S (PC, Steam).\",\n"
        "    \"options\": {\n        \"skip_mipmap\": false,\n        \"flip_png_files\": true,\n        \"use_new_hash\": true\n    }\n}\n";
    save(target / "pack.json", info, std::char_traits<char>::length(info));
    std::printf("%zu made, %zu skipped. The pack is in %s\n", made.load(), skipped.size(), target.u8string().c_str());
    return skipped.empty() ? 0 : 2;
}

int main(int argc, char** argv) {
    std::vector<std::string> args;
#ifdef _WIN32
    (void)argv;
    SetConsoleOutputCP(CP_UTF8);
    int n = 0;
    if (wchar_t** w = CommandLineToArgvW(GetCommandLineW(), &n)) { for (int i = 1; i < n; i++) args.push_back(fs::path(w[i]).u8string()); LocalFree(w); }
    (void)argc;
#else
    args.assign(argv + 1, argv + argc);
#endif
    try { return run(args); }
    catch (const std::exception& e) { std::fprintf(stderr, "%s\n", e.what()); return 1; }
}
