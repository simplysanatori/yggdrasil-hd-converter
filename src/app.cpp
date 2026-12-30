#include "app.h"
#include <cctype>
#include <cstdio>
#include <thread>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace fs = std::filesystem;

// ---- options ---------------------------------------------------------------------------------

const std::string& optionValue(const Args& args, size_t& i) {
    if (i + 1 >= args.size() || args[i + 1].empty()) throw Error(args[i] + " needs a value.");
    return args[++i];
}

int optionNumber(const Args& args, size_t& i, int most) {
    const std::string name = args[i], text = optionValue(args, i);
    int n = 0;
    try { n = std::stoi(text); } catch (const std::logic_error&) {}
    if (n < 1 || n > most) throw Error(name + " needs a number from 1 to " + std::to_string(most) + ".");
    return n;
}

// ---- folders ---------------------------------------------------------------------------------

// by file identity, so links and upper or lower case don't matter
static bool inside(fs::path p, const fs::path& folder) {
    std::error_code e;
    for (;; p = p.parent_path()) {
        if (fs::exists(p, e) && fs::equivalent(p, folder, e)) return true;
        if (p == p.parent_path()) return false;
    }
}

static fs::path real(const fs::path& p) {
    std::error_code e;
    fs::path q = fs::weakly_canonical(fs::absolute(p), e);
    return e ? fs::absolute(p) : q;
}

Folders checkFolders(const std::string& ds, const std::string& pc, const std::string& out, bool overwrite) {
    Folders f;
    std::error_code e;
    f.pc = pc.empty() ? findPcGame() : fs::u8path(pc);
    if (f.pc.empty()) throw Error("Dragon Quest XI S wasn't found in your Steam libraries. Give its folder with --pc.");
    f.paks = pakFolder(f.pc);
    if (f.paks.empty()) throw Error("Dragon Quest XI S isn't in " + f.pc.u8string() + ". Give the folder that has \"Game\" in it.");
    f.ds = fs::u8path(ds);
    if (!fs::is_regular_file(f.ds, e)) throw Error("The 3DS game file " + ds + " doesn't exist.");

    f.out = real(fs::u8path(out));
    fs::path pcRoot = real(f.paks);
    if (pcRoot.filename() == "Paks" && pcRoot.parent_path().filename() == "Content") pcRoot = pcRoot.parent_path().parent_path().parent_path();
    if (inside(f.out, pcRoot) || inside(f.out, real(f.pc))) throw Error("The output folder is inside the PC game. Pick another folder.");
    if (f.out == real(f.ds).parent_path()) throw Error("The output folder is the 3DS game's own folder. Pick another folder.");
    if (fs::exists(f.out, e) && !fs::is_directory(f.out, e)) throw Error("The output is a file, not a folder.");
    if (fs::is_directory(f.out, e) && !overwrite) {
        fs::directory_iterator it(f.out, e);
        if (e) throw Error("The output folder can't be read.");
        if (it != fs::directory_iterator()) throw Error("The output folder isn't empty. Pick another one or add --overwrite.");
    }
    std::printf("PC game:  %s\n3DS game: %s\n", f.pc.u8string().c_str(), ds.c_str());
    std::fflush(stdout);
    return f;
}

void makeFolder(const fs::path& p) {
    std::error_code e;
    fs::create_directories(p, e);
    if (!fs::is_directory(p, e)) throw Error("The output folder can't be made.");
}

void saveFile(const fs::path& p, const void* data, size_t size) {
#ifdef __EMSCRIPTEN__
    // the page takes each file as it is made, so nothing piles up in memory
    EM_ASM({ Module.takeFile(UTF8ToString($0), HEAPU8.slice($1, $1 + $2)); }, p.generic_u8string().c_str(), data, size);
    return;
#endif
    std::ofstream f(p, std::ios::binary);
    f.write(static_cast<const char*>(data), std::streamsize(size));
    f.close();
    if (!f) throw Error("The file " + p.u8string() + " can't be written. Is the disk full?");
}

// ---- games -----------------------------------------------------------------------------------

// Low-level messages start in lower case and don't say which game they are about.
template <class Make> static auto opened(const char* game, Make make) {
    try { return make(); }
    catch (const Error& x) {
        const std::string m = x.what();
        if (!std::islower(static_cast<unsigned char>(m[0]))) throw;
        throw Error(std::string(game) + " can't be read: " + m + ".");
    }
}

std::unique_ptr<DsGame> openDsGame(const Folders& f) {
    return opened("The 3DS game", [&] { return std::make_unique<DsGame>(f.ds); });
}

std::unique_ptr<PcGame> openPcGame(const Folders& f, const std::unordered_set<std::string>& wanted) {
    return opened("The PC game", [&] { return std::make_unique<PcGame>(f.paks, wanted); });
}

void runOn(int threads, const std::function<void()>& work) {
    if (threads < 2) { work(); return; }
    std::vector<std::thread> pool;
    for (int t = 0; t < threads; t++) pool.emplace_back(work);
    for (auto& t : pool) t.join();
}

// ---- start -----------------------------------------------------------------------------------

int runApp(int argc, char** argv, int (*run)(const Args&)) {
    Args args;
#ifdef _WIN32
    (void)argc;
    (void)argv;
    SetConsoleOutputCP(CP_UTF8);
    int n = 0;
    if (wchar_t** w = CommandLineToArgvW(GetCommandLineW(), &n)) {
        for (int i = 1; i < n; i++) args.push_back(fs::path(w[i]).u8string());
        LocalFree(w);
    }
#else
    args.assign(argv + 1, argv + argc);
#endif
    try { return run(args); }
    catch (const std::exception& e) { std::fprintf(stderr, "%s\n", e.what()); return 1; }
}
