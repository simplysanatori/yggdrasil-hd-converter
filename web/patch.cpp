#include "patch.h"
#include <algorithm>

static const size_t kWindow = 4u << 20;         // xdelta3 refuses very large windows

static void number(Bytes& out, uint64_t n) {    // base 128, highest part first
    uint8_t b[10];
    int k = 0;
    do { b[k++] = uint8_t(n & 127); n >>= 7; } while (n);
    while (k--) out.push_back(uint8_t(b[k] | (k ? 128 : 0)));
}

static uint32_t adler32(const uint8_t* p, size_t n) {
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < n; i++) { a = (a + p[i]) % 65521; b = (b + a) % 65521; }
    return b << 16 | a;
}

// One window. Its source is the same stretch of the original file. sum: check sum of the result, if known.
static void window(Bytes& out, uint64_t at, size_t size, const Bytes& data, const Bytes& steps, const Bytes& places, const uint32_t* sum) {
    Bytes body;
    number(body, size);
    body.push_back(0);                          // nothing is packed further
    number(body, data.size());
    number(body, steps.size());
    number(body, places.size());
    if (sum) for (int s = 24; s >= 0; s -= 8) body.push_back(uint8_t(*sum >> s));
    out.push_back(sum ? 5 : 1);                 // has a source, has a check sum
    number(out, size);
    number(out, at);
    number(out, body.size() + data.size() + steps.size() + places.size());
    for (const Bytes* b : {static_cast<const Bytes*>(&body), &data, &steps, &places}) out.insert(out.end(), b->begin(), b->end());
}

static void copyStep(Bytes& steps, Bytes& places, size_t from, size_t n) { steps.push_back(19); number(steps, n); number(places, from); }
static void addStep(Bytes& steps, Bytes& data, const uint8_t* p, size_t n) { steps.push_back(1); number(steps, n); data.insert(data.end(), p, p + n); }

Bytes patchHeader() { return {0xd6, 0xc3, 0xc4, 0, 0}; }

Bytes patchSame(uint64_t from, uint64_t to) {
    Bytes out;
    while (from < to) {
        const size_t n = size_t(std::min<uint64_t>(to - from, kWindow));
        Bytes steps, places;
        copyStep(steps, places, 0, n);
        window(out, from, n, {}, steps, places, nullptr);
        from += n;
    }
    return out;
}

Bytes patchChanged(uint64_t at, const Bytes& before, const Bytes& after) {
    if (before.size() != after.size()) throw Error("the film changed its size");
    const size_t kSkip = 16;                    // shorter equal runs aren't worth a step of their own
    Bytes out;
    for (size_t w = 0; w < after.size(); w += kWindow) {
        const size_t n = std::min(kWindow, after.size() - w);
        const uint8_t *a = before.data() + w, *b = after.data() + w;
        Bytes data, steps, places;
        size_t i = 0, start = 0;                // start: first byte not written yet
        while (i < n) {
            size_t e = i;
            while (e < n && a[e] == b[e]) e++;
            if (e - i >= kSkip || (e == n && e > i)) {
                if (i > start) addStep(steps, data, b + start, i - start);
                copyStep(steps, places, i, e - i);
                start = e;
            }
            i = e;
            while (i < n && a[i] != b[i]) i++;
        }
        if (n > start) addStep(steps, data, b + start, n - start);
        const uint32_t sum = adler32(b, n);
        window(out, at + w, n, data, steps, places, &sum);
    }
    return out;
}
