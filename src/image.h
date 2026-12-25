// Small picture types shared by every part.
#pragma once
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

using Bytes = std::vector<uint8_t>;

// A plain message for the person using the program.
struct Error : std::runtime_error { using std::runtime_error::runtime_error; };

// 8 bit RGBA, top row first, colour not multiplied by alpha.
struct Image8 {
    int w = 0, h = 0;
    Bytes px;
    Image8() = default;
    Image8(int w_, int h_) : w(w_), h(h_), px(size_t(w_) * h_ * 4) {}
    uint8_t* at(int x, int y) { return &px[(size_t(y) * w + x) * 4]; }
    const uint8_t* at(int x, int y) const { return &px[(size_t(y) * w + x) * 4]; }
};

// Little-endian readers that refuse to leave the buffer.
inline const uint8_t* need(const Bytes& d, size_t o, size_t n) {
    if (o > d.size() || n > d.size() - o) throw Error("the file is damaged or cut short");
    return d.data() + o;
}
inline uint16_t u16(const Bytes& d, size_t o) { auto p = need(d, o, 2); return uint16_t(p[0] | p[1] << 8); }
inline uint32_t u32(const Bytes& d, size_t o) { auto p = need(d, o, 4); return p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24; }
inline uint64_t u64(const Bytes& d, size_t o) { return u32(d, o) | uint64_t(u32(d, o + 4)) << 32; }
