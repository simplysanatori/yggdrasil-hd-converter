#include "ds.h"
#include <algorithm>
#include <cstring>
#include <set>

// ---- container -------------------------------------------------------------------------------

DsGame::DsGame(const std::filesystem::path& file) : f_(new BigFile(file)) {
    if (!f_->ok()) throw Error("The 3DS game file can't be opened.");
    if (f_->size() < 0x4200) throw Error("That is not a 3DS game file.");
    Bytes h = f_->read(0, 0x200);
    uint64_t base = 0;
    if (!std::memcmp(&h[0x100], "NCSD", 4)) { base = uint64_t(u32(h, 0x120)) * 0x200; h = f_->read(base, 0x200); }
    else if (u32(h, 0) == 0x2020) throw Error("That is a CIA file. The program needs the game as a .3ds file.");
    if (std::memcmp(&h[0x100], "NCCH", 4)) throw Error("That is not a 3DS game file.");
    const char* locked = "This 3DS game file is encrypted. The program needs a decrypted one and can't decrypt it for you.";
    uint64_t rom = base + uint64_t(u32(h, 0x1b0)) * 0x200;
    bool clear = h[0x18f] & 4;
    if (!u32(h, 0x1b0)) throw Error("This 3DS game file has no game data in it.");
    if (rom + 0x60 > f_->size()) throw Error("The 3DS game file is cut short.");
    Bytes iv = f_->read(rom, 0x60);
    if (std::memcmp(iv.data(), "IVFC", 4)) throw Error(clear ? "The 3DS game file is damaged." : locked);
    uint32_t bits = u32(iv, 0x4c);
    if (bits > 24) throw Error("The 3DS game file is damaged.");
    uint64_t block = 1ull << bits, l3 = rom + (0x60 + uint64_t(u32(iv, 8)) + block - 1) / block * block;
    Bytes t = f_->read(l3, 0x28);
    if (u32(t, 0) != 0x28) throw Error("The 3DS game file is damaged.");
    if (std::max(u32(t, 0x10), u32(t, 0x20)) > (64u << 20)) throw Error("The 3DS game file is damaged.");
    Bytes dirs = f_->read(l3 + u32(t, 0x0c), u32(t, 0x10)), files = f_->read(l3 + u32(t, 0x1c), u32(t, 0x20));
    walk(dirs, files, 0, "", l3 + u32(t, 0x24), 0);
    if (!has("ui/common_2d.pack") || !has("ui/item/a_arm_0001.bch")) throw Error("That 3DS game is not Dragon Quest XI.");
}

static std::string utf16Name(const Bytes& d, size_t o, uint32_t n) {
    std::string s;
    need(d, o, n);
    for (uint32_t i = 0; i + 1 < n; i += 2) { uint16_t c = u16(d, o + i); s += c < 128 ? char(c) : '?'; }
    return s;
}

void DsGame::walk(const Bytes& dirs, const Bytes& files, uint32_t dir, const std::string& prefix, uint64_t data, int depth) {
    if (depth > 32) throw Error("The 3DS game file is damaged.");
    size_t guard = 0;
    for (uint32_t f = u32(dirs, dir + 12); f != 0xffffffffu; f = u32(files, f + 4)) {
        files_[prefix + utf16Name(files, size_t(f) + 0x20, u32(files, f + 0x1c))] = {data + u64(files, f + 8), u64(files, f + 16)};
        if (++guard > 1000000) throw Error("The 3DS game file is damaged.");
    }
    for (uint32_t d = u32(dirs, dir + 8); d != 0xffffffffu; d = u32(dirs, d + 4)) {
        walk(dirs, files, d, prefix + utf16Name(dirs, size_t(d) + 0x18, u32(dirs, d + 0x14)) + "/", data, depth + 1);
        if (++guard > 1000000) throw Error("The 3DS game file is damaged.");
    }
}

Bytes DsGame::read(const std::string& name) { return unpackBlz(readRaw(name)); }

Bytes DsGame::readRaw(const std::string& name) {
    auto it = files_.find(name);
    if (it == files_.end()) throw Error("the 3DS game doesn't have this file");
    if (it->second.second > (256ull << 20)) throw Error("the file is damaged or cut short");
    return f_->read(it->second.first, it->second.second);
}

// Backwards LZ: the packed part sits at the end and is read from the end.
Bytes unpackBlz(const Bytes& d) {
    if (d.size() < 8) return d;
    uint32_t a = u32(d, d.size() - 8), add = u32(d, d.size() - 4);
    size_t head = a >> 24, packed = a & 0xffffff;
    if (head < 8 || head > 0x20 || packed > d.size() || packed < head || add >= (1u << 26)) return d;
    Bytes out(d);
    out.resize(d.size() + add);
    size_t src = d.size() - head, dst = out.size(), end = d.size() - packed;
    while (src > end) {
        uint8_t flags = out[--src];
        for (int i = 0; i < 8 && src > end; i++) {
            if (flags & (0x80 >> i)) {
                if (src < end + 2) return d;
                src -= 2;
                unsigned v = out[src] | out[src + 1] << 8, n = (v >> 12) + 3, back = (v & 0xfff) + 3;
                while (n--) {
                    if (!dst || dst - 1 + back >= out.size()) return d;
                    dst--;
                    out[dst] = out[dst + back];
                }
            } else {
                if (!dst) return d;
                out[--dst] = out[--src];
            }
        }
    }
    return out;
}

// ---- where the textures are ------------------------------------------------------------------

static const int kBits[14] = {32, 24, 16, 16, 16, 16, 16, 8, 8, 8, 4, 4, 4, 8};
static size_t levelSize(int f, int w, int h) { return size_t(w) * h * kBits[f] / 8; }

static size_t findTag(const Bytes& d, const char* tag, size_t n, size_t from) {
    auto i = std::search(d.begin() + std::min(from, d.size()), d.end(), tag, tag + n, [](uint8_t a, char b) { return a == uint8_t(b); });
    return i == d.end() ? std::string::npos : size_t(i - d.begin());
}
static std::string text(const Bytes& d, size_t o) {
    std::string s;
    while (o < d.size() && d[o] && s.size() < 256) s += char(d[o++]);
    return s;
}

static void addFlims(const Bytes& d, std::vector<DsTexture>& out) {
    // SARC archives give the names: end of file -> name, start
    std::map<size_t, std::pair<std::string, size_t>> named;
    for (size_t o = 0; (o = findTag(d, "SARC", 4, o)) != std::string::npos; o++) try {
        if (d.size() - o < 0x20 || u16(d, o + 6) != 0xfeff) continue;
        size_t data = o + u32(d, o + 12), n = u16(d, o + 0x1a), names = o + 0x20 + 16 * n + 8;
        for (size_t i = 0; i < n; i++) {
            size_t e = o + 0x20 + 16 * i, a = data + u32(d, e + 8), b = data + u32(d, e + 12);
            if (b >= a + 0x28 && b <= d.size()) named[b - 0x28] = {text(d, names + 4 * (u32(d, e + 4) & 0xffffff)), a};
        }
    } catch (const Error&) {}
    static const int conv[14] = {7, 8, 9, 5, 6, 3, 1, 2, 4, 0, 12, 13, 10, 11};   // file number -> PICA number
    for (size_t o = 0; (o = findTag(d, "FLIM\xff\xfe", 6, o)) != std::string::npos; o++) try {
        if (std::memcmp(need(d, o + 0x14, 4), "imag", 4)) continue;
        size_t p = o + 0x1c;
        DsTexture t;
        int w = u16(d, p), h = u16(d, p + 2), f = *need(d, p + 6, 1), turn = *need(d, p + 7, 1);
        size_t size = u32(d, p + 8);
        f = f == 18 ? 10 : f == 19 ? 11 : f < 14 ? conv[f] : -1;
        if (f < 0 || !w || !h || w > 1024 || h > 1024) continue;
        auto up8 = [](int v) { int q = 8; while (q < v) q *= 2; return q; };
        t.w = up8(w); t.h = up8(h);
        if (turn == 4 || turn == 8) { std::swap(t.w, t.h); t.turn = turn; }
        t.format = f;
        auto it = named.find(o);
        if (it != named.end()) { t.name = it->second.first; t.off = it->second.second; }
        else { if (size > o) continue; t.name = "?"; t.off = o - size; }
        t.size = levelSize(f, t.w, t.h);
        need(d, t.off, t.size);
        out.push_back(t);
    } catch (const Error&) {}
}

static void addBchs(const Bytes& d, std::vector<DsTexture>& out) {
    for (size_t o = 0; (o = findTag(d, "BCH\0", 4, o)) != std::string::npos; o++) try {
        size_t main = u32(d, o + 8), strings = u32(d, o + 12), gpu = u32(d, o + 16), data = u32(d, o + 20);
        if (main > 0x100) continue;
        size_t table = o + main + 0x24, list = u32(d, table), n = u32(d, table + 4);
        if (n > 4000) continue;
        for (size_t i = 0; i < n; i++) try {
            size_t q = o + main + u32(d, o + main + list + 4 * i), cmd = o + gpu + u32(d, q);
            DsTexture t;
            t.format = *need(d, q + 0x18, 1);
            t.name = text(d, o + strings + u32(d, q + 0x1c));
            uint32_t dim = u32(d, cmd);
            t.h = dim & 0x7ff; t.w = dim >> 16 & 0x7ff;
            bool found = false;
            for (int k = 0; k < 0x40 && !found; k += 8) {
                uint32_t reg = u32(d, cmd + k + 4) & 0xffff;
                if (reg == 0x85 || reg == 0x95 || reg == 0x9d) { t.off = o + data + u32(d, cmd + k); found = true; }
            }
            if (!found || t.format > 13 || !t.w || !t.h || t.w % 8 || t.h % 8) continue;
            t.size = levelSize(t.format, t.w, t.h);
            need(d, t.off, t.size);
            out.push_back(t);
        } catch (const Error&) {}
    } catch (const Error&) {}
}

std::vector<DsTexture> findTextures(const Bytes& d) {
    std::vector<DsTexture> v;
    addFlims(d, v);
    addBchs(d, v);
    for (auto& t : v) t.hash = cityHash64(d.data() + t.off, t.size);
    return v;
}

// ---- PICA pictures -> RGBA -------------------------------------------------------------------

static uint8_t e4(unsigned v) { return uint8_t(v << 4 | v); }
static uint8_t e5(unsigned v) { return uint8_t(v << 3 | v >> 2); }
static uint8_t e6(unsigned v) { return uint8_t(v << 2 | v >> 4); }

static void etcBlock(const uint8_t* p, const uint8_t* alpha, Image8& im, int bx, int by) {
    static const int mod[8][2] = {{2, 8}, {5, 17}, {9, 29}, {13, 42}, {18, 60}, {24, 80}, {33, 106}, {47, 183}};
    uint64_t c = 0, a = 0;
    for (int i = 7; i >= 0; i--) { c = c << 8 | p[i]; if (alpha) a = a << 8 | alpha[i]; }
    bool diff = c >> 33 & 1, flip = c >> 32 & 1;
    int base[2][3];
    for (int k = 0; k < 3; k++) {
        if (diff) {
            int s = 59 - 8 * k, v = int(c >> s & 31), d = int(c >> (s - 3) & 7);
            d = (d ^ 4) - 4;
            base[0][k] = e5(unsigned(v)); base[1][k] = e5(unsigned(uint8_t(v + d)));
        } else {
            int s = 60 - 8 * k;
            base[0][k] = e4(c >> s & 15); base[1][k] = e4(c >> (s - 4) & 15);
        }
    }
    int tab[2] = {int(c >> 37 & 7), int(c >> 34 & 7)};
    for (int x = 0; x < 4; x++) for (int y = 0; y < 4; y++) {
        int t = 4 * x + y, half = flip ? y >= 2 : x >= 2, m = mod[tab[half]][c >> t & 1];
        if (c >> (16 + t) & 1) m = -m;
        uint8_t* o = im.at(bx + x, by + y);
        for (int k = 0; k < 3; k++) o[k] = uint8_t(std::min(255, std::max(0, base[half][k] + m)));
        o[3] = alpha ? e4(a >> (4 * t) & 15) : 255;
    }
}

Image8 decodeStored(const uint8_t* p, int f, int w, int h) {
    Image8 im(w, h);
    size_t tile = size_t(64) * kBits[f] / 8;
    for (int ty = 0; ty < h; ty += 8) for (int tx = 0; tx < w; tx += 8, p += tile) {
        if (f >= 12) {
            for (int b = 0; b < 4; b++) {
                const uint8_t* q = p + b * (f == 13 ? 16 : 8);
                etcBlock(f == 13 ? q + 8 : q, f == 13 ? q : nullptr, im, tx + (b & 1) * 4, ty + (b >> 1) * 4);
            }
            continue;
        }
        for (int i = 0; i < 64; i++) {
            int x = (i & 1) | (i >> 2 & 1) << 1 | (i >> 4 & 1) << 2, y = (i >> 1 & 1) | (i >> 3 & 1) << 1 | (i >> 5 & 1) << 2;
            uint8_t* o = im.at(tx + x, ty + y);
            auto set = [&](uint8_t r, uint8_t g, uint8_t b, uint8_t a) { o[0] = r; o[1] = g; o[2] = b; o[3] = a; };
            const uint8_t* q = p + i * kBits[f] / 8;
            unsigned v = kBits[f] == 16 ? q[0] | q[1] << 8 : q[0], n = i & 1 ? q[0] >> 4 : q[0] & 15;
            switch (f) {
            case 0: set(q[3], q[2], q[1], q[0]); break;
            case 1: set(q[2], q[1], q[0], 255); break;
            case 2: set(e5(v >> 11), e5(v >> 6 & 31), e5(v >> 1 & 31), v & 1 ? 255 : 0); break;
            case 3: set(e5(v >> 11), e6(v >> 5 & 63), e5(v & 31), 255); break;
            case 4: set(e4(v >> 12), e4(v >> 8 & 15), e4(v >> 4 & 15), e4(v & 15)); break;
            case 5: set(q[1], q[1], q[1], q[0]); break;
            case 6: set(q[1], q[0], 0, 255); break;
            case 7: set(q[0], q[0], q[0], 255); break;
            case 8: set(0, 0, 0, q[0]); break;
            case 9: { uint8_t l = e4(v >> 4); set(l, l, l, e4(v & 15)); break; }
            case 10: { uint8_t l = e4(n); set(l, l, l, 255); break; }
            case 11: set(0, 0, 0, e4(n)); break;
            }
        }
    }
    return im;
}

static Image8 turned(const Image8& a, int turn, bool back) {
    if (turn != 4 && turn != 8) return a;
    Image8 b(a.h, a.w);
    for (int y = 0; y < b.h; y++) for (int x = 0; x < b.w; x++) {
        const uint8_t* s = turn == 8 ? a.at(y, x) : back ? a.at(y, a.h - 1 - x) : a.at(a.w - 1 - y, x);
        std::memcpy(b.at(x, y), s, 4);
    }
    return b;
}
Image8 upright(const Image8& s, int turn) { return turned(s, turn, false); }
Image8 asStored(const Image8& s, int turn) { return turned(s, turn, true); }

// ---- CityHash64 v1.1 (Google, MIT), the version Azahar names its textures with ------------------

namespace {
const uint64_t K0 = 0xc3a5c85c97cb3127ull, K1 = 0xb492b66fbe98f273ull, K2 = 0x9ae16a3b2f90404full;
uint64_t r8(const uint8_t* p) { uint64_t v = 0; for (int i = 7; i >= 0; i--) v = v << 8 | p[i]; return v; }
uint64_t r4(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24; }
uint64_t rot(uint64_t v, int s) { return s ? v >> s | v << (64 - s) : v; }
uint64_t mix(uint64_t v) { return v ^ v >> 47; }
uint64_t swap(uint64_t v) { uint64_t r = 0; for (int i = 0; i < 8; i++) r = r << 8 | (v >> 8 * i & 255); return r; }
uint64_t h16(uint64_t u, uint64_t v, uint64_t m = 0x9ddfea08eb382d69ull) { uint64_t a = (u ^ v) * m; a ^= a >> 47; uint64_t b = (v ^ a) * m; b ^= b >> 47; return b * m; }
struct Two { uint64_t a, b; };
Two weak(const uint8_t* s, uint64_t a, uint64_t b) {
    uint64_t w = r8(s), x = r8(s + 8), y = r8(s + 16), z = r8(s + 24);
    a += w; b = rot(b + a + z, 21); uint64_t c = a; a += x + y; b += rot(a, 44); return {a + z, b + c};
}
}
uint64_t cityHash64(const uint8_t* s, size_t n) {
    uint64_t mul = K2 + n * 2;
    if (n <= 16) {
        if (n >= 8) { uint64_t a = r8(s) + K2, b = r8(s + n - 8); return h16(rot(b, 37) * mul + a, (rot(a, 25) + b) * mul, mul); }
        if (n >= 4) return h16(n + (r4(s) << 3), r4(s + n - 4), mul);
        if (n) { uint32_t y = s[0] + (uint32_t(s[n >> 1]) << 8), z = uint32_t(n) + (uint32_t(s[n - 1]) << 2); return mix(y * K2 ^ z * K0) * K2; }
        return K2;
    }
    if (n <= 32) {
        uint64_t a = r8(s) * K1, b = r8(s + 8), c = r8(s + n - 8) * mul, d = r8(s + n - 16) * K2;
        return h16(rot(a + b, 43) + rot(c, 30) + d, a + rot(b + K2, 18) + c, mul);
    }
    if (n <= 64) {
        uint64_t a = r8(s) * K2, b = r8(s + 8), c = r8(s + n - 24), d = r8(s + n - 32), e = r8(s + 16) * K2, f = r8(s + 24) * 9, g = r8(s + n - 8), h = r8(s + n - 16) * mul;
        uint64_t u = rot(a + g, 43) + (rot(b, 30) + c) * 9, v = ((a + g) ^ d) + f + 1, w = swap((u + v) * mul) + h;
        uint64_t x = rot(e + f, 42) + c, y = (swap((v + w) * mul) + g) * mul, z = e + f + c;
        a = swap((x + z) * mul + y) + b;
        return mix((z + a) * mul + d + h) * mul + x;
    }
    uint64_t x = r8(s + n - 40), y = r8(s + n - 16) + r8(s + n - 56), z = h16(r8(s + n - 48) + n, r8(s + n - 24));
    Two v = weak(s + n - 64, n, z), w = weak(s + n - 32, y + K1, x);
    x = x * K1 + r8(s);
    for (n = (n - 1) & ~size_t(63); n; n -= 64, s += 64) {
        x = rot(x + y + v.a + r8(s + 8), 37) * K1;
        y = rot(y + v.b + r8(s + 48), 42) * K1;
        x ^= w.b; y += v.a + r8(s + 40); z = rot(z + w.a, 33) * K1;
        v = weak(s, v.b * K1, x + w.a);
        w = weak(s + 32, z + w.b, y + r8(s + 16));
        std::swap(z, x);
    }
    return h16(h16(v.a, w.a) + mix(y) * K1 + z, h16(v.b, w.b) + x);
}
