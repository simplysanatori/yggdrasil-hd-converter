#include "voices.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <sstream>
extern "C" {
#include "clhca.h"
}

static const double kPi = 3.14159265358979323846;

// ---- the list of lines -----------------------------------------------------------------------

std::vector<FilmPlan> parseLines(const std::string& text) {
    std::vector<FilmPlan> films;
    std::istringstream in(text);
    int number = 0;
    for (std::string l; std::getline(in, l);) {
        number++;
        if (!l.empty() && l.back() == '\r') l.pop_back();
        if (l.empty() || l[0] == '#') continue;
        std::vector<std::string> f;
        std::istringstream row(l);
        for (std::string c; std::getline(row, c, '\t');) f.push_back(c);
        try {
            auto real = [](const std::string& s) { std::istringstream i(s); i.imbue(std::locale::classic()); double v; if (!(i >> v) || !i.eof()) throw std::invalid_argument(s); return v; };
            if (f.size() == 6 && f[0] == "film") {
                FilmPlan p;
                p.id = f[1]; p.file = f[2]; p.size = std::stoull(f[3]); p.crc = uint32_t(std::stoul(f[4], nullptr, 16)); p.level = real(f[5]);
                films.push_back(p);
            } else if (f.size() == 8 && f[0] == "line") {
                auto it = std::find_if(films.begin(), films.end(), [&](const FilmPlan& p) { return p.id == f[2]; });
                if (it == films.end()) throw std::invalid_argument(f[2]);
                it->lines[f[1]].push_back({real(f[3]), real(f[4]), f[5], std::stoi(f[6]), size_t(std::stoull(f[7]))});
            } else throw std::invalid_argument(l);
        } catch (const std::logic_error&) { throw Error("The list of lines is damaged at line " + std::to_string(number) + "."); }
    }
    return films;
}

// ---- the PC game's clips ---------------------------------------------------------------------

Sound decodeClip(const Bytes& file, int clip) {
    const char* odd = "the PC game's voice file is not the expected one";
    static const char tag[] = "sabf";
    auto i = std::search(file.begin(), file.end(), tag, tag + 4);
    if (i == file.end()) throw Error(odd);
    const Bytes d(i, file.end());
    size_t table = (size_t(0x10) + need(d, 9, 1)[0] + 1 + 15) / 16 * 16;    // after the bank's name
    if (std::memcmp(need(d, table + 0x30, 4), "mtrl", 4)) throw Error(odd);
    size_t list = u32(d, table + 0x38);
    if (clip < 0 || clip >= u16(d, list + 4)) throw Error(odd);
    size_t e = list + u32(d, list + 0x10 + 4 * size_t(clip));
    if (need(d, e, 0x20)[5] != 7) throw Error(odd);                         // 7: HCA
    size_t extra = e + u16(d, e + 2), at = extra + 0x10, n = size_t(u32(d, e + 0x14)) + u32(d, e + 0x18);
    if (n < 0x10 || need(d, extra, 0x10)[0x0d]) throw Error(odd);
    n -= 0x10;
    Bytes h(need(d, at, n), need(d, at, n) + n);

    std::unique_ptr<clHCA, void (*)(clHCA*)> dec(clHCA_new(), clHCA_delete);
    int head = n >= 8 ? clHCA_isOurFile(h.data(), 8) : -1;
    clHCA_stInfo info;
    if (!dec || head < 0 || size_t(head) > n || clHCA_DecodeHeader(dec.get(), h.data(), unsigned(head)) < 0 || clHCA_getInfo(dec.get(), &info) < 0) throw Error(odd);
    if (info.encryptionEnabled || info.channelCount < 1 || info.channelCount > 2 || size_t(info.blockCount) * info.blockSize > n - size_t(head)) throw Error(odd);
    Sound out;
    out.channels = int(info.channelCount);
    out.rate = int(info.samplingRate);
    const size_t c = info.channelCount, all = size_t(info.blockCount) * info.samplesPerBlock;
    std::vector<float> s(all * c);
    for (size_t b = 0; b < info.blockCount; b++) {
        if (clHCA_DecodeBlock(dec.get(), &h[size_t(head) + b * info.blockSize], info.blockSize) < 0) throw Error("a voice clip in the PC game is damaged");
        clHCA_ReadSamples(dec.get(), &s[b * info.samplesPerBlock * c]);
    }
    if (size_t(info.encoderDelay) + info.sampleCount > all) throw Error(odd);
    auto first = s.begin() + std::ptrdiff_t(info.encoderDelay * c);
    out.s.assign(first, first + std::ptrdiff_t(info.sampleCount * c));
    return out;
}

static double bessel0(double x) { double s = 1, t = 1; for (int k = 1; k < 40; k++) { t *= (x / 2 / k) * (x / 2 / k); s += t; } return s; }

Sound toStereo48k(const Sound& in) {
    Sound out;
    out.channels = 2;
    out.rate = kRate;
    const size_t n = in.frames();
    auto at = [&](size_t f, int side) { return in.s[f * size_t(in.channels) + size_t(in.channels == 2 ? side : 0)]; };
    if (in.rate == kRate) { out.s.resize(n * 2); for (size_t f = 0; f < n; f++) for (int c = 0; c < 2; c++) out.s[f * 2 + size_t(c)] = at(f, c); return out; }
    if (in.rate != 44100) throw Error("a voice clip in the PC game has an unknown sample rate");
    // 48000/44100 = 160/147: 160 sets of a 64 step low-pass
    const int up = 160, down = 147, half = 32;
    static const std::vector<float> table = [&] {
        std::vector<float> t(size_t(up) * half * 2);
        for (int p = 0; p < up; p++) {
            double sum = 0, w[half * 2];
            for (int k = 0; k < half * 2; k++) {
                double x = k - (half - 1) - double(p) / up, a = kPi * x * .97, r = x / half;
                w[k] = (std::abs(x) < 1e-9 ? 1 : std::sin(a) / a) * (std::abs(r) < 1 ? bessel0(9 * std::sqrt(1 - r * r)) : 0);
                sum += w[k];
            }
            for (int k = 0; k < half * 2; k++) t[size_t(p * half * 2 + k)] = float(w[k] / sum);
        }
        return t;
    }();
    const size_t m = (n * up + down - 1) / down;
    out.s.resize(m * 2);
    for (size_t f = 0; f < m; f++) {
        const size_t pos = f * down, base = pos / up;
        const float* w = &table[(pos % up) * half * 2];
        for (int c = 0; c < 2; c++) {
            float v = 0;
            for (int k = 0; k < half * 2; k++) { std::ptrdiff_t q = std::ptrdiff_t(base) + k - (half - 1); if (q >= 0 && size_t(q) < n) v += w[k] * at(size_t(q), c); }
            out.s[f * 2 + size_t(c)] = v;
        }
    }
    return out;
}

// ---- mixing ----------------------------------------------------------------------------------

// The largest value within half steps on each side.
static std::vector<float> widest(const std::vector<float>& x, size_t half) {
    std::vector<float> r(x.size());
    std::vector<size_t> q(x.size());
    size_t head = 0, tail = 0, next = 0;
    for (size_t i = 0; i < x.size(); i++) {
        for (; next < x.size() && next <= i + half; next++) { while (tail > head && x[q[tail - 1]] <= x[next]) tail--; q[tail++] = next; }
        while (q[head] + half < i) head++;
        r[i] = x[q[head]];
    }
    return r;
}
// The mean within half steps on each side; the ends are held.
static std::vector<float> smooth(const std::vector<float>& x, size_t half) {
    std::vector<float> r(x.size());
    if (x.empty()) return r;
    const std::ptrdiff_t n = std::ptrdiff_t(x.size()), h = std::ptrdiff_t(half);
    auto at = [&](std::ptrdiff_t i) { return double(x[size_t(std::clamp<std::ptrdiff_t>(i, 0, n - 1))]); };
    double s = 0;
    for (std::ptrdiff_t i = -h; i <= h; i++) s += at(i);
    for (std::ptrdiff_t i = 0; i < n; i++) { r[size_t(i)] = float(s / double(2 * h + 1)); s += at(i + h + 1) - at(i - h); }
    return r;
}

MixReport mixVoices(std::vector<int16_t>& film, const std::vector<Line>& lines, const std::vector<const Sound*>& clips, double level) {
    const double early = .04;               // the 3DS films run this much ahead of the PC scenes
    const float quiet = .55f;               // the film's own sound while somebody speaks, about 5 dB down
    MixReport rep;
    const size_t n = film.size() / 2;
    std::vector<float> v(n * 2), env(n), act(n);
    for (size_t i = 0; i < lines.size(); i++) {
        const std::vector<float>& s = clips[i]->s;
        std::ptrdiff_t p = std::ptrdiff_t((lines[i].at - early) * kRate);
        size_t from = p < 0 ? size_t(-p) : 0, to = size_t(std::max<std::ptrdiff_t>(p, 0)), len = s.size() / 2;
        if (to >= n || from >= len) { rep.cut++; continue; }
        size_t take = std::min(len - from, n - to);
        if (take < len - from) rep.cut++;
        for (size_t k = 0; k < take * 2; k++) v[to * 2 + k] += s[from * 2 + k] * float(lines[i].volume);
        rep.lines++;
    }
    auto peak = [&](size_t f) { return std::max(std::abs(v[f * 2]), std::abs(v[f * 2 + 1])); };
    auto loudness = [&](auto&& value) {     // where somebody speaks
        double s = 0; size_t c = 0;
        for (size_t f = 0; f < n; f++) if (peak(f) > .02f) { for (size_t k = 0; k < 2; k++) { double x = value(f * 2 + k); s += x * x; } c += 2; }
        return c ? 10 * std::log10(s / double(c) + 1e-18) : -180.;
    };
    if (level < 0) { float g = float(std::pow(10, (level - loudness([&](size_t k) { return v[k]; })) / 20)); for (auto& x : v) x *= g; }
    rep.voice = loudness([&](size_t k) { return v[k]; });
    rep.film = loudness([&](size_t k) { return film[k] / 32768.; });
    for (size_t f = 0; f < n; f++) env[f] = peak(f) > .01f ? 1.f : 0.f;
    act = smooth(widest(env, 12000), 4800);
    for (size_t f = 0; f < n; f++) {
        for (size_t k = 0; k < 2; k++) v[f * 2 + k] += film[f * 2 + k] / 32768.f * (1 - (1 - quiet) * act[f]);
        env[f] = peak(f);
    }
    env = widest(env, 240);                 // a limiter: turn down before a peak, not at it
    for (auto& x : env) x = -std::min(1.f, .97f / std::max(x, 1e-6f));
    env = smooth(widest(env, 240), 240);
    for (size_t f = 0; f < n; f++) {
        rep.lowest = std::min(rep.lowest, double(-env[f]));
        for (size_t k = 0; k < 2; k++) film[f * 2 + k] = int16_t(std::clamp(v[f * 2 + k] * -env[f], -1.f, 1.f) * 32767);
    }
    return rep;
}
