#include "film.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>

static const int kStep[89] = {7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767};
static const int kNext[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

namespace {
struct Adpcm {
    int index = 0, last = 0;
    int decode(int n) {
        int d = ((2 * (n & 7) + 1) * kStep[index]) >> 3;
        last = std::clamp(n & 8 ? last - d : last + d, -32768, 32767);
        index = std::clamp(index + kNext[n & 7], 0, 88);
        return last;
    }
    int encode(int s) {
        int best = 0, off = 1 << 30;
        for (int n = 0; n < 16; n++) { Adpcm t = *this; int e = std::abs(t.decode(n) - s); if (e < off) { off = e; best = n; } }
        decode(best);
        return best;
    }
};
}

// A packet: 4 bytes of state for each side, then groups of 128 bytes left and 128 bytes right.
static size_t groups(size_t bytes) {
    if (bytes < 8 || (bytes - 8) % 256) throw Error("the film's sound is stored in an unknown way");
    return (bytes - 8) / 256;
}

Film::Film(Bytes file) : d_(std::move(file)) {
    const char* odd = "the film is damaged or of an unknown kind";
    auto byte = [&](size_t o) -> uint8_t { if (o >= d_.size()) throw Error(odd); return d_[o]; };
    size_t q = 0, block = 0;
    int audio = -1;
    Packet part[16];
    auto number = [&] { unsigned v = 0; for (int k = 0; k < 4; k++) { uint8_t b = byte(q++); v = v << 7 | (k == 3 ? b : b & 0x7f); if (!(b & 0x80)) break; } return v; };
    while (q + 14 < d_.size()) {
        const size_t start = q;
        if (d_[q] == 0x4c && d_[q + 1] == 0x32) {           // a header with the list of streams
            block = size_t(d_[q + 12] << 8 | d_[q + 13]) + 1;
            q += 14;
            for (;;) {
                unsigned type = number(), n = number();
                if (type == 2) { audio = byte(q); if (byte(q + 1) != 1) throw Error("the film's sound is stored in an unknown way"); }
                q += n;
                if (!type) break;
            }
        }
        if (!block) throw Error(odd);
        int flags = byte(q++);
        if (flags & 2) q += 2;
        while (q < start + block && q < d_.size() && d_[q]) {
            int left = 0;
            uint8_t cur = 0;
            auto bit = [&] { if (!left) { cur = byte(q++); left = 8; } return cur >> --left & 1; };
            auto length = [&] { int n = 1; while (!bit()) if (++n > 32) throw Error(odd); return n; };
            auto bits = [&](int n) { uint64_t v = 0; while (n--) v = v * 2 + uint64_t(bit()); return v; };
            uint64_t stream = bits(length());
            bool end = bit();
            if (end) { bits(length()); bit(); bits(length() * 2 + 26); }
            size_t n = size_t(bits(13)) + 1;
            if (stream > 15 || n > block || n > d_.size() - q) throw Error(odd);
            if (int(stream) == audio) {
                part[stream].push_back({q, n});
                if (end) { packets_.push_back(std::move(part[stream])); part[stream].clear(); }
            }
            q += n;
        }
        if (!(flags & 1)) q = start + block;
        else if (q < d_.size() && !d_[q]) q++;
    }
    if (packets_.empty()) throw Error("the film has no sound");
    for (auto& p : packets_) { size_t n = 0; for (auto& s : p) n += s.n; groups(n); }
}

size_t Film::soundBytes() const { size_t n = 0; for (auto& p : packets_) for (auto& s : p) n += s.n; return n; }

Bytes Film::gather(const Packet& p) const {
    Bytes b;
    for (auto& s : p) b.insert(b.end(), d_.begin() + std::ptrdiff_t(s.at), d_.begin() + std::ptrdiff_t(s.at + s.n));
    return b;
}

std::vector<int16_t> Film::sound() const {
    std::vector<int16_t> out;
    out.reserve(soundBytes() * 2);
    for (auto& p : packets_) {
        Bytes b = gather(p);
        size_t n = groups(b.size()), o = out.size();
        out.resize(o + n * 512);
        for (size_t side = 0; side < 2; side++) {
            const uint8_t* h = &b[side * 4];
            Adpcm a{std::min(h[0] | h[1] << 8, 88), int16_t(h[2] | h[3] << 8)};
            for (size_t g = 0; g < n; g++) for (size_t i = 0; i < 128; i++) {
                int x = b[8 + g * 256 + side * 128 + i];
                out[o + (g * 256 + i * 2) * 2 + side] = int16_t(a.decode(x & 15));
                out[o + (g * 256 + i * 2 + 1) * 2 + side] = int16_t(a.decode(x >> 4));
            }
        }
    }
    return out;
}

void Film::setSound(const std::vector<int16_t>& s) {
    Adpcm a[2];
    size_t o = 0;
    for (auto& p : packets_) {
        size_t size = 0;
        for (auto& q : p) size += q.n;
        size_t n = groups(size);
        if (o + n * 512 > s.size()) throw Error("the new sound is too short");
        Bytes b(size);
        for (size_t side = 0; side < 2; side++) {
            uint8_t* h = &b[side * 4];
            h[0] = uint8_t(a[side].index); h[1] = 0; h[2] = uint8_t(a[side].last); h[3] = uint8_t(a[side].last >> 8);
            for (size_t g = 0; g < n; g++) for (size_t i = 0; i < 128; i++) {
                int lo = a[side].encode(s[o + (g * 256 + i * 2) * 2 + side]), hi = a[side].encode(s[o + (g * 256 + i * 2 + 1) * 2 + side]);
                b[8 + g * 256 + side * 128 + i] = uint8_t(lo | hi << 4);
            }
        }
        size_t at = 0;
        for (auto& q : p) { std::memcpy(&d_[q.at], &b[at], q.n); at += q.n; }
        o += n * 512;
    }
}
