// What both programs share: options, folders and messages.
#pragma once
#include "ds.h"
#include "pc.h"
#include <functional>
#include <memory>

using Args = std::vector<std::string>;

// The value after option i; moves i on to it.
const std::string& optionValue(const Args& args, size_t& i);
int optionNumber(const Args& args, size_t& i, int most);

struct Folders { std::filesystem::path ds, pc, paks, out; };
// Finds the PC game when pc is empty and refuses an output folder that could do harm. Writes nothing.
Folders checkFolders(const std::string& ds, const std::string& pc, const std::string& out, bool overwrite);
std::unique_ptr<DsGame> openDsGame(const Folders& f);
std::unique_ptr<PcGame> openPcGame(const Folders& f, const std::unordered_set<std::string>& wanted);

void makeFolder(const std::filesystem::path& p);
void saveFile(const std::filesystem::path& p, const void* data, size_t size);

// For the web page: how many files are coming, and a finished film for the patch.
void expectFiles(size_t count);
void filmMade(DsGame& game, const std::string& name, const Bytes& film);

// The two programs.
int makeTextures(const Args& args);
int makeFilms(const Args& args);

// Runs work on this many threads, in place for one.
void runOn(int threads, const std::function<void()>& work);

// Hands the options to run as UTF-8 and prints its errors.
int runApp(int argc, char** argv, int (*run)(const Args&));
