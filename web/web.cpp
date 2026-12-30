// The web page's side: runs in a worker and hands every file to worker.js as it is made.
//   textures|voices, then the same options as the programs
#include "app.h"
#include "miniz.h"
#include "patch.h"
#include <cstdio>
#include <emscripten.h>
#include <map>

static std::map<uint64_t, uint64_t> pieces;     // where the finished films start and end in the 3DS game file

static void takePatch(double at, const Bytes& b) {
    EM_ASM({ Module.takePatch($0, HEAPU8.slice($1, $1 + $2)); }, at, b.data(), b.size());
}

void expectFiles(size_t count) { EM_ASM({ Module.expect($0); }, count); }

void saveFile(const std::filesystem::path& p, const void* data, size_t size) {
    const uint32_t crc = uint32_t(mz_crc32(MZ_CRC32_INIT, static_cast<const uint8_t*>(data), size));
    EM_ASM({ Module.takeFile(UTF8ToString($0), HEAPU8.slice($1, $1 + $2), $3 >>> 0); }, p.generic_u8string().c_str(), data, size, crc);
}

void filmMade(DsGame& game, const std::string& name, const Bytes& film) {
    const uint64_t at = game.where(name);
    takePatch(double(at), patchChanged(at, game.readRaw(name), film));
    pieces[at] = at + film.size();
    EM_ASM({ Module.takePlace(UTF8ToString($0), $1); }, name.c_str(), double(at));
}

int main(int argc, char** argv) {
    const Args args(argv + 2, argv + argc);
    try {
        if (std::string(argv[1]) == "textures") return makeTextures(args);
        const int code = makeFilms(args);
        takePatch(-1, patchHeader());
        uint64_t at = 0;                        // what lies between the films stays as it is
        for (auto& p : pieces) { if (p.first > at) takePatch(double(at), patchSame(at, p.first)); at = p.second; }
        takePatch(double(at), patchSame(at, std::filesystem::file_size(std::filesystem::u8path(args.at(1)))));
        return code;
    } catch (const std::exception& e) { std::fprintf(stderr, "%s\n", e.what()); return 1; }
}
