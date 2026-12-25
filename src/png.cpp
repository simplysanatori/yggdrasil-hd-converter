#include "png.h"
#include <algorithm>
#include <cstdlib>
#include "miniz.h"

static void put32(Bytes& o, uint32_t v) { for (int s = 24; s >= 0; s -= 8) o.push_back(uint8_t(v >> s)); }
static void chunk(Bytes& o, const char* tag, const Bytes& d) {
    put32(o, uint32_t(d.size()));
    size_t at = o.size();
    o.insert(o.end(), tag, tag + 4);
    o.insert(o.end(), d.begin(), d.end());
    put32(o, uint32_t(mz_crc32(MZ_CRC32_INIT, &o[at], o.size() - at)));
}

Bytes encodePng(const Image8& im) {
    size_t row = size_t(im.w) * 4;
    Bytes raw, line(row), best(row), zero(row);
    raw.reserve((row + 1) * size_t(im.h));
    for (int y = 0; y < im.h; y++) {
        const uint8_t *s = im.at(0, y), *up = y ? im.at(0, y - 1) : zero.data();
        long low = -1; uint8_t kind = 0;
        for (uint8_t f = 0; f < 5; f++) {               // the filter with the smallest sum wins
            long sum = 0;
            for (size_t i = 0; i < row; i++) {
                int a = i >= 4 ? s[i - 4] : 0, b = up[i], c = i >= 4 ? up[i - 4] : 0, p = 0;
                if (f == 1) p = a;
                else if (f == 2) p = b;
                else if (f == 3) p = (a + b) / 2;
                else if (f == 4) { int e = a + b - c, pa = std::abs(e - a), pb = std::abs(e - b), pc = std::abs(e - c); p = pa <= pb && pa <= pc ? a : pb <= pc ? b : c; }
                line[i] = uint8_t(s[i] - p);
                sum += std::abs(int(int8_t(line[i])));
            }
            if (low < 0 || sum < low) { low = sum; kind = f; best = line; }
        }
        raw.push_back(kind);
        raw.insert(raw.end(), best.begin(), best.end());
    }
    mz_ulong n = mz_compressBound(mz_ulong(raw.size()));
    Bytes z(n);
    if (mz_compress2(z.data(), &n, raw.data(), mz_ulong(raw.size()), 9) != MZ_OK) throw Error("the picture can't be packed");
    z.resize(n);
    Bytes o = {0x89, 'P', 'N', 'G', 13, 10, 26, 10}, h;
    put32(h, uint32_t(im.w)); put32(h, uint32_t(im.h));
    for (uint8_t v : {8, 6, 0, 0, 0}) h.push_back(v);
    chunk(o, "IHDR", h); chunk(o, "IDAT", z); chunk(o, "IEND", {});
    return o;
}
