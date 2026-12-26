// PC side: finds Dragon Quest XI S and decodes pictures from its pak files.
#pragma once
#include "file.h"
#include <memory>
#include <unordered_map>
#include <unordered_set>

std::filesystem::path findPcGame();                                     // empty when no Steam library has it
std::filesystem::path pakFolder(const std::filesystem::path& game);     // empty when there are no pak files

class PcGame {
public:
    // wanted: file names inside the paks, without extension. Only the game's own paks are read, never mods.
    PcGame(const std::filesystem::path& paks, const std::unordered_set<std::string>& wanted);
    Image8 texture(const std::string& name);
    Bytes read(const std::string& file);                                // file: with extension
private:
    struct Entry { BigFile* pak; uint64_t off, packed, size; uint32_t method; std::vector<std::pair<uint64_t, uint64_t>> blocks; };
    void index(BigFile& f, const std::unordered_set<std::string>& wanted);
    std::vector<std::unique_ptr<BigFile>> paks_;
    std::unordered_map<std::string, Entry> files_;
};
