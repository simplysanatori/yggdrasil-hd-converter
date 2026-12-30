// 3DS side: finds files in a decrypted .3ds/.cci/.cxi and decodes the textures in them.
#pragma once
#include "file.h"
#include <map>
#include <memory>

struct DsTexture {
    std::string name;
    int w = 0, h = 0;       // size as stored
    int format = 0;         // PICA number, the same one Azahar uses in file names
    int turn = 0;           // 4: stored turned by 90 degrees, 8: stored mirrored along the diagonal
    size_t off = 0, size = 0;
    uint64_t hash = 0;      // CityHash64 of the stored bytes, Azahar's texture name
};

class DsGame {
public:
    explicit DsGame(const std::filesystem::path& file);
    bool has(const std::string& name) const { return files_.count(name) != 0; }
    Bytes read(const std::string& name);                    // unpacked
    Bytes readRaw(const std::string& name);                 // as stored
    uint64_t where(const std::string& name) const { return files_.at(name).first; }     // its place in the game file
private:
    void walk(const Bytes& dirs, const Bytes& files, uint32_t dir, const std::string& prefix, uint64_t data, int depth);
    std::unique_ptr<BigFile> f_;
    std::map<std::string, std::pair<uint64_t, uint64_t>> files_;
};

uint64_t cityHash64(const uint8_t* s, size_t n);
Bytes unpackBlz(const Bytes& d);                            // returns the input when it isn't packed
std::vector<DsTexture> findTextures(const Bytes& d);
Image8 decodeStored(const uint8_t* p, int format, int w, int h);
Image8 upright(const Image8& stored, int turn);             // the way it is seen in the game
Image8 asStored(const Image8& seen, int turn);              // and back
