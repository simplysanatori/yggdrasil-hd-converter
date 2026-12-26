#include "ds.h"
#include "film.h"
#include "pc.h"
#include "voices.h"
#include "miniz.h"
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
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
    "Yggdrasil Dub: makes voiced films for Dragon Quest XI (3DS) from your own copies of the\n"
    "3DS game and Dragon Quest XI S (PC, Steam).\n\n"
    "  yggdrasil-dub --3ds \"<game>.3ds\" --out \"<folder>\" --voices en\n\n"
    "  --3ds FILE       the 3DS game, decrypted (.3ds, .cci or .cxi)\n"
    "  --out FOLDER     where the films go; must be empty or new\n"
    "  --voices en|jp   English or Japanese voices; English when left out\n"
    "  --pc FOLDER      the PC game's folder; found through Steam when left out\n"
    "  --overwrite      write into the folder even if it isn't empty\n"
    "  --threads N      how many films to make at once, 2 when left out\n"
    "  --only NUMBER    only this film, such as 002\n";

static bool inside(fs::path p, const fs::path& folder) {
    std::error_code e;
    for (;; p = p.parent_path()) {
        if (fs::exists(p, e) && fs::equivalent(p, folder, e)) return true;
        if (p == p.parent_path()) return false;
    }
}
static fs::path real(const fs::path& p) { std::error_code e; fs::path q = fs::weakly_canonical(fs::absolute(p), e); return e ? fs::absolute(p) : q; }

static void save(const fs::path& p, const Bytes& d) {
    std::ofstream f(p, std::ios::binary);
    f.write(reinterpret_cast<const char*>(d.data()), std::streamsize(d.size()));
    f.close();
    if (!f) throw Error("The file " + p.u8string() + " can't be written. Is the disk full?");
}

static int run(const std::vector<std::string>& args) {
    std::string ds, out, pc, only, language = "en";
    bool overwrite = false;
    int threads = 2;
    for (size_t i = 0; i < args.size(); i++) {
        const std::string& a = args[i];
        auto value = [&]() -> std::string { if (i + 1 >= args.size() || args[i + 1].empty()) throw Error(a + " needs a value."); return args[++i]; };
        if (a == "--3ds") ds = value();
        else if (a == "--out") out = value();
        else if (a == "--pc") pc = value();
        else if (a == "--only") only = value();
        else if (a == "--voices") { language = value(); if (language != "en" && language != "jp") throw Error("--voices needs en or jp."); }
        else if (a == "--overwrite") overwrite = true;
        else if (a == "--threads") { try { threads = std::stoi(value()); } catch (const std::logic_error&) { threads = 0; } if (threads < 1 || threads > 16) throw Error("--threads needs a number from 1 to 16."); }
        else if (a == "--help" || a == "-h") { std::fputs(kUsage, stdout); return 0; }
        else throw Error("Unknown option " + a + ". Use --help to see the options.");
    }
    if (ds.empty() || out.empty()) { std::fputs(kUsage, stderr); return 1; }
    std::vector<FilmPlan> films = parseLines(builtInLines());
    films.erase(std::remove_if(films.begin(), films.end(), [&](const FilmPlan& f) { return !f.lines.count(language) || (!only.empty() && f.id != only); }), films.end());
    if (films.empty()) throw Error("No film matches.");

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
    if (fs::is_directory(target, e) && !overwrite && fs::directory_iterator(target, e) != fs::directory_iterator()) throw Error("The output folder isn't empty. Pick another one or add --overwrite.");

    std::printf("PC game:  %s\n3DS game: %s\n", pcFolder.u8string().c_str(), ds.c_str());
    std::fflush(stdout);
    auto opened = [](const char* what, auto&& make) {
        try { return make(); }
        catch (const Error& x) {
            std::string m = x.what();
            throw Error(std::islower(static_cast<unsigned char>(m[0])) ? std::string(what) + " can't be read: " + m + "." : m);
        }
    };
    auto dsGame = opened("The 3DS game", [&] { return std::make_unique<DsGame>(fs::u8path(ds)); });
    std::unordered_set<std::string> wanted;
    for (auto& f : films) for (auto& l : f.lines[language]) wanted.insert(l.bank);
    auto pcGame = opened("The PC game", [&] { return std::make_unique<PcGame>(paks, wanted); });
    fs::path folder = target / "romfs" / "movie";
    fs::create_directories(folder, e);
    if (!fs::is_directory(folder, e)) throw Error("The output folder can't be made.");

    std::atomic<size_t> next{0}, made{0};
    std::mutex lock;
    std::vector<std::thread> pool;
    for (int t = 0; t < threads; t++) pool.emplace_back([&] {
        for (size_t i; (i = next++) < films.size();) {
            const FilmPlan& f = films[i];
            const std::string name = f.file.substr(f.file.rfind('/') + 1);
            try {
                Bytes raw = dsGame->readRaw(f.file);
                if (raw.size() != f.size || uint32_t(mz_crc32(MZ_CRC32_INIT, raw.data(), raw.size())) != f.crc) throw Error("the film is not the one from the Japanese 3DS game");
                Film film(std::move(raw));
                const std::vector<Line>& lines = f.lines.at(language);
                std::map<std::string, Bytes> banks;
                std::map<std::pair<std::string, int>, Sound> clips;
                std::vector<const Sound*> use;
                for (auto& l : lines) {
                    auto key = std::make_pair(l.bank, l.clip);
                    if (!clips.count(key)) {
                        if (!banks.count(l.bank)) banks[l.bank] = pcGame->read(l.bank + ".uexp");
                        Sound s = decodeClip(banks[l.bank], l.clip);
                        if (s.frames() != l.samples) throw Error("the PC game's voices are not the expected ones");
                        clips[key] = toStereo48k(s);
                    }
                    use.push_back(&clips[key]);
                }
                std::vector<int16_t> sound = film.sound();
                MixReport r = mixVoices(sound, lines, use, language == "en" ? 0 : f.level);
                film.setSound(sound);
                save(folder / name, film.file());
                made++;
                std::lock_guard<std::mutex> l(lock);
                std::printf("%s: %d lines, voices %.1f dB, film %.1f dB%s\n", name.c_str(), r.lines, r.voice, r.film, r.cut ? ", some end with the film" : "");
                std::fflush(stdout);
            } catch (const std::exception& x) {
                std::lock_guard<std::mutex> l(lock);
                std::printf("Skipped %s: %s\n", name.c_str(), x.what());
                std::fflush(stdout);
            }
        }
    });
    for (auto& t : pool) t.join();
    if (!made) throw Error("No film could be made. Is this the Japanese 3DS game, and the PC game from Steam?");
    std::printf("%zu of %zu films made. They are in %s\n", made.load(), films.size(), target.u8string().c_str());
    return made == films.size() ? 0 : 2;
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
