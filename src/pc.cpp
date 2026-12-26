#include "pc.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include "miniz.h"
#define BCDEC_IMPLEMENTATION
#define BCDEC_STATIC
#include "bcdec.h"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

// ---- where the game is -----------------------------------------------------------------------

static std::vector<fs::path> steamFolders() {
    std::vector<fs::path> v;
#ifdef _WIN32
    const struct { HKEY root; const wchar_t *key, *value; } keys[] = {
        {HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath"},
        {HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Valve\\Steam", L"InstallPath"}};
    for (auto& k : keys) {
        wchar_t b[1024]; DWORD n = sizeof b;
        if (RegGetValueW(k.root, k.key, k.value, RRF_RT_REG_SZ, nullptr, b, &n) == ERROR_SUCCESS) v.emplace_back(b);
    }
    v.emplace_back(L"C:\\Program Files (x86)\\Steam");
#else
    if (const char* home = std::getenv("HOME"))
        for (const char* s : {".local/share/Steam", ".steam/steam", ".steam/root", ".var/app/com.valvesoftware.Steam/.local/share/Steam", "snap/steam/common/.local/share/Steam"})
            v.push_back(fs::path(home) / s);
#endif
    return v;
}

fs::path pakFolder(const fs::path& game) {
    std::error_code e;
    for (const char* s : {"Game/Content/Paks", "Content/Paks", "Paks", "."}) {
        fs::path p = game / fs::path(s);
        if (fs::is_regular_file(p / "pakchunk0-WindowsNoEditor.pak", e)) return p.lexically_normal();
    }
    return {};
}

fs::path findPcGame() {
    std::vector<fs::path> libs;
    for (auto& s : steamFolders()) {
        libs.push_back(s);
        std::ifstream f(s / "steamapps" / "libraryfolders.vdf", std::ios::binary);
        for (std::string l; std::getline(f, l);) {      //  "path"    "D:\\SteamLibrary"
            std::vector<std::string> q;
            for (size_t i = 0; i < l.size(); i++) if (l[i] == '"') {
                std::string t;
                for (i++; i < l.size() && l[i] != '"'; i++) { if (l[i] == '\\' && i + 1 < l.size()) i++; t += l[i]; }
                q.push_back(t);
            }
            if (q.size() == 2 && q[0] == "path") libs.push_back(fs::u8path(q[1]));
        }
    }
    std::error_code e;
    for (auto& l : libs) {
        fs::path g = l / "steamapps" / "common" / "DRAGON QUEST XI S";
        if (!pakFolder(g).empty()) return g;
        // the folder's case can differ on Linux
        fs::directory_iterator d(l / "steamapps" / "common", fs::directory_options::skip_permission_denied, e), end;
        for (; !e && d != end; d.increment(e)) {
            std::string n = d->path().filename().u8string();
            std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return char(std::toupper(c)); });
            if (n == "DRAGON QUEST XI S" && !pakFolder(d->path()).empty()) return d->path();
        }
    }
    return {};
}

// ---- pak files -------------------------------------------------------------------------------

// The game hides names with this key and file data with its opposite.
static const uint8_t kKey[8] = {0xde, 0xad, 0xfa, 0xde, 0xbe, 0xef, 0xca, 0xfe};

PcGame::PcGame(const fs::path& folder, const std::unordered_set<std::string>& wanted) {
    for (int i = 0; i < 2; i++) {
        paks_.emplace_back(new BigFile(folder / ("pakchunk" + std::to_string(i) + "-WindowsNoEditor.pak")));
        if (!paks_.back()->ok()) throw Error("The PC game file pakchunk" + std::to_string(i) + "-WindowsNoEditor.pak can't be opened.");
        index(*paks_.back(), wanted);
    }
    if (files_.empty()) throw Error("The PC game's files are not the expected ones. The program needs Dragon Quest XI S from Steam.");
}

void PcGame::index(BigFile& f, const std::unordered_set<std::string>& wanted) {
    const char* other = "This version of the PC game stores its files in a way the program doesn't know.";
    if (f.size() < 44) throw Error("The PC game files are cut short.");
    Bytes foot = f.read(f.size() - 44, 44);
    if (u32(foot, 0) != 0x5a6f12e1 || u32(foot, 4) != 4) throw Error(other);
    uint64_t at = u64(foot, 8), size = u64(foot, 16);
    if (size > (512ull << 20)) throw Error(other);
    Bytes d = f.read(at, size);
    size_t p = 0;
    int n = int(u32(d, p)); p += 4;
    if (n < 1 || n > 1024) throw Error(other);
    std::string mount(reinterpret_cast<const char*>(need(d, p, size_t(n))), size_t(n) - 1); p += size_t(n);
    while (!mount.compare(0, 3, "../")) mount.erase(0, 3);
    uint32_t count = u32(d, p); p += 4;
    std::string name;
    for (uint32_t i = 0; i < count; i++) {
        int len = int(u32(d, p)); p += 4;
        bool wide = len < 0; size_t c = size_t(wide ? -int64_t(len) : len);
        if (!c || c > 4096) throw Error(other);
        name = mount;
        const uint8_t* s = need(d, p, wide ? c * 2 : c);
        for (size_t k = 0; k + 1 < c; k++) name += char(wide ? s[2 * k] ^ kKey[k % 8] : s[k]);
        p += wide ? c * 2 : c;
        Entry e{&f, u64(d, p), u64(d, p + 8), u64(d, p + 16), u32(d, p + 24), {}};
        p += 48;                                        // the last 20 are a check sum
        if (e.method) {
            uint32_t b = u32(d, p); p += 4;
            need(d, p, size_t(b) * 16);
            for (uint32_t k = 0; k < b; k++, p += 16) e.blocks.emplace_back(u64(d, p), u64(d, p + 8));
        }
        p += 5;
        size_t dot = name.rfind('.');
        if (dot != std::string::npos && !name.compare(dot, std::string::npos, ".uexp") && wanted.count(name.substr(0, dot))) files_[name] = std::move(e);
    }
}

Bytes PcGame::read(const std::string& file) {
    auto it = files_.find(file);
    if (it == files_.end()) throw Error("the PC game doesn't have this file");
    const Entry& e = it->second;
    if (e.method > 1 || e.size > (256u << 20)) throw Error("the PC file is stored in an unknown way");
    if (!e.method) {                                    // as it is, after a 53 byte copy of its entry
        Bytes d = e.pak->read(e.off + 53, e.size);      // some are hidden with the key, others only turned over
        size_t n = std::min<size_t>(d.size(), 4096), keyed = 0, turned = 0;
        for (size_t i = 0; i < n; i++) { keyed += d[i] == uint8_t(~kKey[i % 8]); turned += d[i] == 0xff; }
        for (size_t i = 0; i < d.size(); i++) d[i] ^= keyed >= turned ? uint8_t(~kKey[i % 8]) : uint8_t(0xff);
        return d;
    }
    Bytes out(static_cast<size_t>(e.size));
    size_t at = 0;
    for (auto& b : e.blocks) {
        if (b.second < b.first || b.second - b.first > (64u << 20)) throw Error("the PC game's file is damaged");
        Bytes z = e.pak->read(b.first, b.second - b.first);
        for (size_t i = 0; i < z.size(); i++) z[i] ^= uint8_t(~kKey[i % 8]);
        mz_ulong n = mz_ulong(out.size() - at);
        if (mz_uncompress(out.data() + at, &n, z.data(), mz_ulong(z.size())) != MZ_OK) throw Error("the PC game's file is damaged");
        at += n;
    }
    if (at != out.size()) throw Error("the PC game's file is damaged");
    return out;
}

// ---- pictures --------------------------------------------------------------------------------

Image8 PcGame::texture(const std::string& name) {
    Bytes x = read(name + ".uexp");
    static const char tag[] = "PF_";
    for (auto i = x.begin(); (i = std::search(i, x.end(), tag, tag + 3)) != x.end(); ++i) {
        size_t p = size_t(i - x.begin()), n = 0;
        while (p + n < x.size() && x[p + n] && n < 32) n++;
        if (p < 16 || p + n + 40 > x.size() || u32(x, p - 4) != n + 1) continue;
        std::string fmt(x.begin() + std::ptrdiff_t(p), x.begin() + std::ptrdiff_t(p + n));
        int w = int(u32(x, p - 16)), h = int(u32(x, p - 12));
        if (w < 1 || h < 1 || w > 16384 || h > 16384) continue;
        size_t q = p + n + 1, size = u32(x, q + 24), data = q + 36;      // first picture size, inline
        Image8 im(w, h);
        if (fmt == "PF_B8G8R8A8") {
            const uint8_t* s = need(x, data, im.px.size());
            for (size_t k = 0; k < im.px.size(); k += 4) { im.px[k] = s[k + 2]; im.px[k + 1] = s[k + 1]; im.px[k + 2] = s[k]; im.px[k + 3] = s[k + 3]; }
        } else if (fmt == "PF_BC7") {
            int bw = (w + 3) / 4, bh = (h + 3) / 4;
            const uint8_t* s = need(x, data, std::max(size, size_t(bw) * bh * 16));
            uint8_t b[64];
            for (int y = 0; y < bh; y++) for (int c = 0; c < bw; c++, s += 16) {
                bcdec_bc7(s, b, 16);
                for (int r = 0; r < 4 && y * 4 + r < h; r++) std::memcpy(im.at(c * 4, y * 4 + r), b + r * 16, size_t(std::min(4, w - c * 4)) * 4);
            }
        } else throw Error("the PC picture has an unknown format (" + fmt + ")");
        return im;
    }
    throw Error("the PC file has no picture in it");
}
