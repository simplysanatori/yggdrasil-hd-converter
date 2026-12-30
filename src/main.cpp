#include "app.h"
#include "engine.h"
#include "png.h"
#include "recipes.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <map>
#include <thread>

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

struct DsPicture { std::string error; Image8 stored; int turn = 0; };

int makeTextures(const Args& args) {
    std::string ds, out, pc, only, recipeFile;
    int part = 1, parts = 1;
    bool overwrite = false;
    int threads = int(std::max(1u, std::thread::hardware_concurrency()));
    for (size_t i = 0; i < args.size(); i++) {
        const std::string& a = args[i];
        auto value = [&] { return optionValue(args, i); };
        if (a == "--3ds") ds = value();
        else if (a == "--out") out = value();
        else if (a == "--pc") pc = value();
        else if (a == "--only") only = value();
        else if (a == "--recipes") recipeFile = value();
        else if (a == "--part") part = optionNumber(args, i, 64);       // the web page shares the work between workers
        else if (a == "--parts") parts = optionNumber(args, i, 64);
        else if (a == "--overwrite") overwrite = true;
        else if (a == "--threads") threads = optionNumber(args, i, 256);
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
    if (parts > 1) {
        std::vector<Recipe> mine;
        for (size_t i = size_t(part - 1); i < recipes.size(); i += size_t(parts)) mine.push_back(recipes[i]);
        recipes = std::move(mine);
    }
    if (recipes.empty()) throw Error("No picture matches.");
    expectFiles(recipes.size());

    const Folders folders = checkFolders(ds, pc, out, overwrite);
    auto dsGame = openDsGame(folders);
    std::unordered_set<std::string> wanted;
    for (auto& r : recipes) wanted.insert(r.pcAsset);
    auto pcGame = openPcGame(folders, wanted);
    makeFolder(folders.out);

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
        runOn(threads, [&] {
            for (size_t i; !stop && (i = next++) < n;) try { job(i); }
                catch (const std::exception& x) { std::lock_guard<std::mutex> l(lock); fatal = x.what(); stop = true; }
        });
        if (stop) { std::printf("\n"); throw Error(fatal); }
    };
    parallel(files.size(), [&](size_t i) {
        std::string error;
        Bytes d;
        std::vector<DsTexture> found;
        try { d = dsGame->read(files[i]->first); found = findTextures(d); } catch (const Error& x) { error = x.what(); }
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
            Image8 p = pcGame->texture(r.pcAsset);
            if (p.w != r.pcW || p.h != r.pcH) throw Error("the PC picture is not the expected one");
            png = encodePng(asStored(makePicture(r, p, upright(pics[i].stored, pics[i].turn)), pics[i].turn));
        } catch (const Error& x) { error = x.what(); }
        char name[96];
        std::snprintf(name, sizeof name, "tex1_%dx%d_%016llX_%d_mip0.png", r.w, r.h, static_cast<unsigned long long>(r.hash), r.format);
        if (error.empty()) { saveFile(folders.out / name, png.data(), png.size()); made++; }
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
    saveFile(folders.out / "pack.json", info, std::char_traits<char>::length(info));
    std::printf("%zu made, %zu skipped. The pack is in %s\n", made.load(), skipped.size(), folders.out.u8string().c_str());
    return skipped.empty() ? 0 : 2;
}

#ifndef __EMSCRIPTEN__
int main(int argc, char** argv) { return runApp(argc, argv, makeTextures); }
#endif
