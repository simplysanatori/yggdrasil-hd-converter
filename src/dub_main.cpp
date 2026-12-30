#include "app.h"
#include "film.h"
#include "voices.h"
#include "miniz.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <map>
#include <thread>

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

// Reads one film, mixes the voices into its sound and returns the finished file.
static Bytes makeFilm(const FilmPlan& plan, const std::string& language, DsGame& dsGame, PcGame& pcGame, MixReport& report) {
    Bytes raw = dsGame.readRaw(plan.file);
    const uint32_t crc = uint32_t(mz_crc32(MZ_CRC32_INIT, raw.data(), raw.size()));
    if (raw.size() != plan.size || crc != plan.crc) throw Error("the film is not the one from the Japanese 3DS game");
    Film film(std::move(raw));

    const std::vector<Line>& lines = plan.lines.at(language);
    std::map<std::string, Bytes> banks;
    std::map<std::pair<std::string, int>, Sound> clips;
    std::vector<const Sound*> spoken;
    for (const Line& l : lines) {
        const auto key = std::make_pair(l.bank, l.clip);
        if (!clips.count(key)) {
            if (!banks.count(l.bank)) banks[l.bank] = pcGame.read(l.bank + ".uexp");
            const Sound s = decodeClip(banks[l.bank], l.clip);
            if (s.frames() != l.samples) throw Error("the PC game's voices are not the expected ones");
            clips[key] = toStereo48k(s);
        }
        spoken.push_back(&clips[key]);
    }

    std::vector<int16_t> sound = film.sound();
    report = mixVoices(sound, lines, spoken, language == "en" ? 0 : plan.level);
    film.setSound(sound);
    return film.file();
}

int makeFilms(const Args& args) {
    std::string ds, out, pc, only, language = "en";
    bool overwrite = false;
    int threads = 2;
    for (size_t i = 0; i < args.size(); i++) {
        const std::string& a = args[i];
        auto value = [&] { return optionValue(args, i); };
        if (a == "--3ds") ds = value();
        else if (a == "--out") out = value();
        else if (a == "--pc") pc = value();
        else if (a == "--only") only = value();
        else if (a == "--voices") { language = value(); if (language != "en" && language != "jp") throw Error("--voices needs en or jp."); }
        else if (a == "--overwrite") overwrite = true;
        else if (a == "--threads") threads = optionNumber(args, i, 16);
        else if (a == "--help" || a == "-h") { std::fputs(kUsage, stdout); return 0; }
        else throw Error("Unknown option " + a + ". Use --help to see the options.");
    }
    if (ds.empty() || out.empty()) { std::fputs(kUsage, stderr); return 1; }
    std::vector<FilmPlan> films = parseLines(builtInLines());
    films.erase(std::remove_if(films.begin(), films.end(), [&](const FilmPlan& f) { return !f.lines.count(language) || (!only.empty() && f.id != only); }), films.end());
    if (films.empty()) throw Error("No film matches.");
    expectFiles(films.size());

    const Folders folders = checkFolders(ds, pc, out, overwrite);
    auto dsGame = openDsGame(folders);
    std::unordered_set<std::string> wanted;
    for (auto& f : films) for (auto& l : f.lines[language]) wanted.insert(l.bank);
    auto pcGame = openPcGame(folders, wanted);
    const fs::path movies = folders.out / "romfs" / "movie";
    makeFolder(movies);

    std::atomic<size_t> next{0}, made{0};
    std::mutex lock;
    auto work = [&] {
        for (size_t i; (i = next++) < films.size();) {
            const std::string name = films[i].file.substr(films[i].file.rfind('/') + 1);
            std::string error;
            MixReport r;
            try {
                const Bytes film = makeFilm(films[i], language, *dsGame, *pcGame, r);
                saveFile(movies / name, film.data(), film.size());
                filmMade(*dsGame, films[i].file, film);
                made++;
            } catch (const std::exception& x) { error = x.what(); }
            std::lock_guard<std::mutex> l(lock);
            if (!error.empty()) std::printf("Skipped %s: %s\n", name.c_str(), error.c_str());
            else std::printf("%s: %d lines, voices %.1f dB, film %.1f dB%s\n", name.c_str(), r.lines, r.voice, r.film, r.cut ? ", some end with the film" : "");
            std::fflush(stdout);
        }
    };
    runOn(threads, work);
    if (!made) throw Error("No film could be made. Is this the Japanese 3DS game, and the PC game from Steam?");
    std::printf("%zu of %zu films made. They are in %s\n", made.load(), films.size(), folders.out.u8string().c_str());
    return made == films.size() ? 0 : 2;
}

#ifndef __EMSCRIPTEN__
int main(int argc, char** argv) { return runApp(argc, argv, makeFilms); }
#endif
