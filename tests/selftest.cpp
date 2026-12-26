// Checks with made-up data only; no game files needed.
#include "ds.h"
#include "engine.h"
#include "film.h"
#include "png.h"
#include "recipes.h"
#include "voices.h"
#include <cmath>
#include <cstdio>
#include <cstring>

static int failed = 0;
#define CHECK(x) do { if (!(x)) { std::printf("failed, line %d: %s\n", __LINE__, #x); failed++; } } while (0)

int main() {
    // texture names
    const struct { size_t n; uint64_t h; } city[] = {{0, 0x9AE16A3B2F90404Full}, {1, 0x57821EFDEE1B7472ull}, {4, 0xDCF15D9B38B260FCull}, {8, 0xD14693440D28F69Aull}, {16, 0xD9B28EC31BE83978ull}, {17, 0xFFB7CD799A150D69ull}, {33, 0x37BD955848865317ull}, {64, 0x98F31C3485EFCAFDull}, {65, 0xDFAC987FBCCBC482ull}, {128, 0xD44ACA4DD8FF4E3Bull}, {255, 0xA11961986B66AB6Aull}, {1000, 0x13763B9280A42CA3ull}, {4096, 0xA90603EB23A61B29ull}};
    for (auto& c : city) { Bytes b(c.n + 1); for (size_t i = 0; i < c.n; i++) b[i] = uint8_t(i * 31 + 7); CHECK(cityHash64(b.data(), c.n) == c.h); }

    // unpacking: three letters and a run of 18 more, packed backwards
    { Bytes u = unpackBlz({0x00, 0xf0, 'A', 'A', 'A', 0x10, 14, 0, 0, 8, 7, 0, 0, 0}); CHECK(u.size() == 21); for (auto c : u) CHECK(c == 'A'); }
    { Bytes plain(100, 0xff); CHECK(unpackBlz(plain) == plain); }

    // RGBA4: the second texel in memory is x=1, the third y=1
    { Bytes d(128); d[2] = 0x3f; d[3] = 0x12; Image8 im = decodeStored(d.data(), 4, 8, 8); const uint8_t want[4] = {0x11, 0x22, 0x33, 0xff}; CHECK(!std::memcmp(im.at(1, 0), want, 4)); }
    { Image8 a(3, 2); for (size_t i = 0; i < a.px.size(); i++) a.px[i] = uint8_t(i); for (int t : {0, 4, 8}) CHECK(asStored(upright(a, t), t).px == a.px); }

    // a drawing put on itself comes back as itself
    { Image8 pc(32, 32), ds(16, 16);
      for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) { bool in = x >= 8 && x < 24 && y >= 8 && y < 24; uint8_t* p = pc.at(x, y); p[0] = 200; p[1] = 100; p[2] = 50; p[3] = in ? 255 : 0; if (!(x % 2) && !(y % 2)) std::memcpy(ds.at(x / 2, y / 2), p, 4); }
      Recipe r; r.m[0] = r.m[4] = .5; Image8 o = makePicture(r, pc, ds);
      CHECK(o.w == 64 && o.h == 64); CHECK(o.at(32, 32)[3] == 255 && std::abs(o.at(32, 32)[0] - 200) < 3 && std::abs(o.at(32, 32)[2] - 50) < 3); CHECK(o.at(4, 4)[3] == 0); }

    // recipes
    CHECK(!parseRecipes(builtInRecipes()).empty());
    try { parseRecipes("nonsense\n"); CHECK(false); } catch (const Error&) {}
    // voices
    { auto films = parseLines(builtInLines()); CHECK(films.size() == 6); for (auto& f : films) for (auto& l : f.lines) for (auto& x : l.second) CHECK(x.at >= 0 && x.samples > 0); }
    try { parseLines("line\ten\t002\tx\n"); CHECK(false); } catch (const Error&) {}
    try { decodeClip(Bytes(500, 7), 0); CHECK(false); } catch (const Error&) {}
    try { Film f(Bytes(5000, 1)); CHECK(false); } catch (const Error&) {}
    { Sound s; s.channels = 1; s.rate = 44100; for (int i = 0; i < 44100; i++) s.s.push_back(float(std::sin(i * 6.283185307 * 1000 / 44100) * .5));
      Sound o = toStereo48k(s); CHECK(o.frames() == 48000); double worst = 0; for (int i = 100; i < 47900; i++) worst = std::max(worst, std::abs(o.s[size_t(i) * 2 + 1] - std::sin(i * 6.283185307 * 1000 / 48000) * .5)); CHECK(worst < .001);
      std::vector<int16_t> film(48000 * 2 * 2, 1000); Line a; a.at = 1.04; Line late; late.at = 9; auto r = mixVoices(film, {a, late}, {&o, &o}, 0);
      CHECK(r.lines == 1 && r.cut == 1); CHECK(film[100] == 999 || film[100] == 1000); CHECK(std::abs(film[(48000 + 12) * 2] - (.5 * 32767 + 550)) < 60); }
    CHECK(encodePng(Image8(5, 3)).size() > 40);
    std::printf(failed ? "%d failed\n" : "all good\n", failed);
    return failed != 0;
}
