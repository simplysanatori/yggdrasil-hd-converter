// Fails when the source or a built program holds anything that looks like game data or a private path.
//   check_repo SOURCE_FOLDER [PROGRAM ...]
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

static int problems = 0;
static void problem(const std::string& where, const std::string& what) {
    std::printf("%s: %s\n", where.c_str(), what.c_str());
    problems++;
}

static std::string load(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) problem(p.u8string(), "can't be read");
    return std::string(std::istreambuf_iterator<char>(f), {});
}

static uint32_t crc32(const std::string& d, size_t from, size_t size) {
    uint32_t c = ~0u;
    for (size_t i = from; i < from + size; i++) {
        c ^= uint8_t(d[i]);
        for (int k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0xedb88320u : 0);
    }
    return ~c;
}

// The first bytes of the kinds of file that must never be here.
static void findMarks(const std::string& name, const std::string& d) {
    using namespace std::string_literals;
    static const std::pair<std::string, const char*> marks[] = {
        {"DDS\x20\x7c"s, "DDS"},                {"\xff\xd8\xff\xe0"s, "JPEG"},          {"GIF\x38\x39\x61"s, "GIF"},
        {"BCH\0\x07"s, "BCH"},                  {"FLIM\xff\xfe\x14"s, "FLIM"},          {"SARC\x14\0"s, "SARC"},
        {"\xc1\x83\x2a\x9e"s, "Unreal asset"},  {"RI\x46\x46"s, "wave sound"},                {"NCCH\0"s, "NCCH"},
        {"sabf\x02"s, "voice bank"},            {"HCA\0\x02"s, "HCA sound"},            {"\xc8\xc3\xc1\0\x02"s, "HCA sound"},
        {"L2\xaa\xab"s, "film"}};
    for (auto& m : marks) if (d.find(m.first) != std::string::npos) problem(name, m.second + " data"s);

    // The Converter writes PNG files, so the mark alone is fine. A real picture has a header with a valid check sum.
    const std::string png = "\x89PNG\r\n\x1a\n";
    for (size_t i = 0; (i = d.find(png, i)) != std::string::npos; i += png.size()) {
        const size_t h = i + png.size();
        if (h + 25 > d.size()) continue;
        uint32_t sum = 0;
        for (size_t k = 21; k < 25; k++) sum = sum << 8 | uint8_t(d[h + k]);
        if (crc32(d, h + 4, 17) == sum) problem(name, "PNG data");
    }

    for (const char* home : {"/home/", "/Users/", "/mnt/", ":\\Users\\"}) {
        const std::string s = home;
        for (size_t i = 0; (i = d.find(s, i)) != std::string::npos; i += s.size())
            if (i + s.size() < d.size() && std::isalnum(static_cast<unsigned char>(d[i + s.size()]))) { problem(name, "a private path"); break; }
    }
}

static void checkRows(const fs::path& file, const std::regex& row) {
    std::istringstream in(load(file));
    size_t count = 0;
    for (std::string l; std::getline(in, l);) {
        if (l.empty() || l[0] == '#') continue;
        count++;
        if (l.size() > 400 || !std::regex_match(l, row)) problem(file.filename().u8string(), "odd line " + l.substr(0, 60));
    }
    std::printf("%s: %zu lines\n", file.filename().u8string().c_str(), count);
}

// Bits per byte of the busiest 4 KB. Packed pictures and sound are over 7.8.
static double busiest(const std::string& d) {
    double most = 0;
    for (size_t i = 0; i + 4096 <= d.size(); i += 4096) {
        int n[256] = {};
        for (size_t k = 0; k < 4096; k++) n[uint8_t(d[i + k])]++;
        double e = 0;
        for (int c : n) if (c) e -= c / 4096. * std::log2(c / 4096.);
        most = std::max(most, e);
    }
    return most;
}

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "check_repo SOURCE_FOLDER [PROGRAM ...]\n"); return 1; }
    const fs::path root = argv[1];
    const std::regex kinds(R"((.*\.(cpp|c|h|md|txt|cmake|tsv|html|js)|LICENSE|\.gitignore))");
    size_t files = 0, bytes = 0;
    for (auto it = fs::recursive_directory_iterator(root); it != fs::recursive_directory_iterator(); ++it) {
        const std::string name = it->path().filename().u8string();
        if (it->is_directory()) { if (name == ".git" || name.rfind("build", 0) == 0) it.disable_recursion_pending(); continue; }
        if (name == ".git") continue;               // a file in a worktree
        const std::string shown = it->path().lexically_relative(root).generic_u8string(), d = load(it->path());
        files++;
        bytes += d.size();
        if (!std::regex_match(name, kinds)) problem(shown, "unexpected kind of file");
        if (d.find('\0') != std::string::npos) problem(shown, "not text");
        findMarks(shown, d);
    }
    std::printf("%zu files, %zu bytes\n", files, bytes);

    const std::string n = R"(\t-?\d+(\.\d+)?)";
    checkRows(root / "recipes" / "recipes.tsv", std::regex(R"([0-9A-F]{16}\t\d+\t\d+\t\d+\t[\w./]{1,64}\t[\w./?]{1,64}\t[\w./]{1,128}\t\d+\t\d+\t(item|face|mask)()" + n + "){10}"));
    checkRows(root / "recipes" / "lines.tsv", std::regex(R"(film\t\d{3}\tmovie/MOVIE_\d{3}\.moflex\t\d+\t[0-9a-f]{8}\t-[\d.]+|line\t(en|jp)\t\d{3}\t[\d.]+\t[\d.]+\t[\w/]{1,128}\t\d+\t\d+)"));

    for (int i = 2; i < argc; i++) {
        const std::string d = load(argv[i]);
        const double e = busiest(d);
        std::printf("%s: %zu bytes, busiest part %.2f bits per byte\n", argv[i], d.size(), e);
        findMarks(argv[i], d);
        if (e > 7.75) problem(argv[i], "a block of packed data");
    }
    std::printf(problems ? "%d problems\n" : "nothing from the games\n", problems);
    return problems != 0;
}
