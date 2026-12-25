#include "engine.h"
#include <algorithm>
#include <cmath>

namespace {

struct Plane {                      // float picture, c values per pixel
    int w = 0, h = 0, c = 0;
    std::vector<float> v;
    Plane() = default;
    Plane(int w_, int h_, int c_) : w(w_), h(h_), c(c_), v(size_t(w_) * h_ * c_) {}
    float* at(int x, int y) { return &v[(size_t(y) * w + x) * c]; }
    const float* at(int x, int y) const { return &v[(size_t(y) * w + x) * c]; }
};

float clamp01(double x) { return float(x < 0 ? 0 : x > 1 ? 1 : x); }
int reflect(int i, int n) { if (n == 1) return 0; while (i < 0 || i >= n) i = i < 0 ? -i : 2 * n - 2 - i; return i; }

Plane premultiplied(const Image8& a) {
    Plane p(a.w, a.h, 4);
    for (size_t i = 0; i < a.px.size(); i += 4) {
        float al = a.px[i + 3] / 255.f;
        for (int k = 0; k < 3; k++) p.v[i + k] = a.px[i + k] / 255.f * al;
        p.v[i + 3] = al;
    }
    return p;
}

// average of s x s squares
Plane box(const Plane& a, int s) {
    Plane o(a.w / s, a.h / s, a.c);
    for (int y = 0; y < o.h; y++) for (int x = 0; x < o.w; x++) for (int k = 0; k < a.c; k++) {
        double t = 0;
        for (int j = 0; j < s; j++) for (int i = 0; i < s; i++) t += a.at(x * s + i, y * s + j)[k];
        o.at(x, y)[k] = float(t / (s * s));
    }
    return o;
}

enum Edge { Zero, Mirror };
Plane blur(const Plane& a, double sigma, Edge edge) {
    int r = (int(std::nearbyint(sigma * 8 + 1)) | 1) / 2;
    std::vector<double> g(size_t(r) + 1);
    double sum = 0;
    for (int i = 0; i <= r; i++) { g[size_t(i)] = std::exp(-i * i / (2 * sigma * sigma)); sum += i ? 2 * g[size_t(i)] : g[0]; }
    for (auto& x : g) x /= sum;
    Plane t(a.w, a.h, a.c), o(a.w, a.h, a.c);
    for (int pass = 0; pass < 2; pass++) {
        const Plane& s = pass ? t : a;
        Plane& d = pass ? o : t;
        int n = pass ? a.h : a.w;
        for (int y = 0; y < a.h; y++) for (int x = 0; x < a.w; x++) {
            double acc[16] = {};
            for (int i = -r; i <= r; i++) {
                int p = (pass ? y : x) + i;
                if (p < 0 || p >= n) { if (edge == Zero) continue; p = reflect(p, n); }
                const float* q = pass ? s.at(x, p) : s.at(p, y);
                double f = g[size_t(std::abs(i))];
                for (int k = 0; k < a.c; k++) acc[k] += f * q[k];
            }
            for (int k = 0; k < a.c; k++) d.at(x, y)[k] = float(acc[k]);
        }
    }
    return o;
}

double cubic(double t) {
    const double a = -.75;
    t = std::fabs(t);
    return t <= 1 ? ((a + 2) * t - (a + 3)) * t * t + 1 : t < 2 ? ((a * t - 5 * a) * t + 8 * a) * t - 4 * a : 0;
}

// enlarge by kScale; the last pixel repeats past the edge
Plane enlarge(const Plane& a, bool smooth) {
    const int s = kScale;
    Plane t(a.w * s, a.h, a.c), o(a.w * s, a.h * s, a.c);
    for (int pass = 0; pass < 2; pass++) {
        const Plane& q = pass ? t : a;
        Plane& d = pass ? o : t;
        int n = pass ? a.h : a.w;
        for (int y = 0; y < d.h; y++) for (int x = 0; x < d.w; x++) {
            double p = ((pass ? y : x) + .5) / s - .5;
            int b = int(std::floor(p));
            for (int k = 0; k < a.c; k++) d.at(x, y)[k] = 0;
            for (int i = smooth ? -1 : 0; i <= (smooth ? 2 : 1); i++) {
                double f = smooth ? cubic(p - b - i) : i ? p - b : 1 - (p - b);
                int e = std::min(n - 1, std::max(0, b + i));
                const float* z = pass ? q.at(x, e) : q.at(e, y);
                for (int k = 0; k < a.c; k++) d.at(x, y)[k] += float(f * z[k]);
            }
        }
    }
    return o;
}

Plane warp(Plane p, const double* m, int W, int H) {
    const int f = kScale;
    double a = m[0], b = m[1], c = m[2], d = m[3], e = m[4], g = m[5], det = a * e - b * d;
    if (std::fabs(det) < 1e-9) throw Error("the recipe is broken");
    int k = std::max(1, int(1 / (f * std::sqrt(std::fabs(det))) + .5));
    if (k > 1) {                    // far larger than needed: whole-number reduction first
        if (p.w < k || p.h < k) throw Error("the recipe is broken");
        p = box(p, k); a *= k; b *= k; d *= k; e *= k; det *= double(k) * k;
    }
    Plane o(W * f, H * f, 4);
    for (int y = 0; y < o.h; y++) for (int x = 0; x < o.w; x++) {
        double X = (x + .5) / f - c, Y = (y + .5) / f - g, u = (e * X - b * Y) / det - .5, v = (a * Y - d * X) / det - .5, s[4] = {};
        double iu = std::floor(u), iv = std::floor(v);
        if (iu < -3 || iv < -3 || iu > p.w + 2 || iv > p.h + 2) continue;
        for (int j = -1; j < 3; j++) {
            int yy = int(iv) + j;
            if (yy < 0 || yy >= p.h) continue;
            double wy = cubic(v - iv - j);
            for (int i = -1; i < 3; i++) {
                int xx = int(iu) + i;
                if (xx < 0 || xx >= p.w) continue;
                double w = wy * cubic(u - iu - i);
                const float* q = p.at(xx, yy);
                for (int n = 0; n < 4; n++) s[n] += w * q[n];
            }
        }
        for (int n = 0; n < 4; n++) o.at(x, y)[n] = clamp01(s[n]);
    }
    return o;
}

// Takes the stair steps out of enlarged lines: averages along the direction of each line, never across it.
Plane smoothEdges(const Plane& r) {
    const int n = 4; const double s = 2.5, sg = 2;
    Plane q(r.w, r.h, 3);
    for (int y = 0; y < r.h; y++) for (int x = 0; x < r.w; x++) {
        double e = 0, f = 0, g = 0;
        for (int k = 0; k < 4; k++) {
            double gx = x && x < r.w - 1 ? (r.at(x + 1, y)[k] - r.at(x - 1, y)[k]) / 2 : 0, gy = y && y < r.h - 1 ? (r.at(x, y + 1)[k] - r.at(x, y - 1)[k]) / 2 : 0;
            e += gx * gx; f += gx * gy; g += gy * gy;
        }
        float* o = q.at(x, y); o[0] = float(e); o[1] = float(f); o[2] = float(g);
    }
    q = blur(q, sg, Mirror);
    Plane out(r.w, r.h, 4);
    for (int y = 0; y < r.h; y++) for (int x = 0; x < r.w; x++) {
        double e = q.at(x, y)[0], f = q.at(x, y)[1], g = q.at(x, y)[2], d = std::sqrt((e - g) * (e - g) + 4 * f * f), l1 = (e + g + d) / 2, l2 = (e + g - d) / 2;
        double tx = e >= g ? -2 * f : -(g - e + d), ty = e >= g ? e - g + d : 2 * f, m = std::hypot(tx, ty);
        if (m > 1e-9) { tx /= m; ty /= m; } else tx = ty = 0;
        double c = (l1 - l2) / (l1 + l2 + 1e-4), acc[4], tot = 1;
        c *= c;
        for (int k = 0; k < 4; k++) acc[k] = r.at(x, y)[k];
        for (int i = 1; i <= n; i++) {
            double w = std::exp(-i * i / (2 * s * s));
            for (int sign = -1; sign <= 1; sign += 2) {
                double X = std::min(r.w - 1., std::max(0., x + sign * i * c * tx)), Y = std::min(r.h - 1., std::max(0., y + sign * i * c * ty));
                int a = std::min(int(X), r.w - 2), b = std::min(int(Y), r.h - 2);
                double fx = X - a, fy = Y - b;
                const float *p0 = r.at(a, b), *p1 = r.at(a + 1, b), *p2 = r.at(a, b + 1), *p3 = r.at(a + 1, b + 1);
                for (int k = 0; k < 4; k++) acc[k] += w * ((1 - fy) * ((1 - fx) * p0[k] + fx * p1[k]) + fy * ((1 - fx) * p2[k] + fx * p3[k]));
                tot += w;
            }
        }
        for (int k = 0; k < 4; k++) out.at(x, y)[k] = float(acc[k] / tot);
    }
    return out;
}

// Sharpens without halos: never goes past the brightest or darkest neighbour.
Plane crisp(const Plane& r) {
    Plane b = blur(r, 1.5, Mirror), o(r.w, r.h, 4);
    for (int y = 0; y < r.h; y++) for (int x = 0; x < r.w; x++) {
        float lo[4] = {9, 9, 9, 9}, hi[4] = {-9, -9, -9, -9}, *d = o.at(x, y);
        for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) {
            const float* q = r.at(reflect(x + i, r.w), reflect(y + j, r.h));
            for (int k = 0; k < 4; k++) { lo[k] = std::min(lo[k], q[k]); hi[k] = std::max(hi[k], q[k]); }
        }
        const float *q = r.at(x, y), *z = b.at(x, y);
        for (int k = 3; k >= 0; k--) { d[k] = std::min(hi[k], std::max(lo[k], q[k] + 2 * (q[k] - z[k]))); if (k < 3) d[k] = std::min(d[k], d[3]); }
    }
    return o;
}

// colour with alpha divided out
Plane straight(const Plane& a) {
    Plane o(a.w, a.h, 3);
    for (size_t i = 0, n = size_t(a.w) * a.h; i < n; i++) for (int k = 0; k < 3; k++) o.v[i * 3 + k] = a.v[i * 4 + k] / std::max(a.v[i * 4 + 3], 1e-3f);
    return o;
}

// 3 equations, 3 right-hand sides, solved in place
void solve3(double a[3][3], double b[3][3]) {
    for (int c = 0; c < 3; c++) {
        int p = c;
        for (int r = c + 1; r < 3; r++) if (std::fabs(a[r][c]) > std::fabs(a[p][c])) p = r;
        for (int k = 0; k < 3; k++) { std::swap(a[c][k], a[p][k]); std::swap(b[c][k], b[p][k]); }
        for (int r = 0; r < 3; r++) if (r != c) {
            double f = a[r][c] / a[c][c];
            for (int k = 0; k < 3; k++) { a[r][k] -= f * a[c][k]; b[r][k] -= f * b[c][k]; }
        }
    }
    for (int r = 0; r < 3; r++) for (int k = 0; k < 3; k++) b[r][k] /= a[r][r];
}

// Gives the drawing the 3DS picture's colours: around every 3DS pixel, 3DS colour = A * PC colour + b.
Plane recolour(const Plane& r4, const Plane& g, double sigma) {
    const int W = g.w, H = g.h, F = kScale;
    Plane r1 = box(r4, F), x = straight(r1), y = straight(g), w(W, H, 1), first(W, H, 8), xx(W, H, 9), xy(W, H, 9);
    size_t n = size_t(W) * H;
    for (size_t i = 0; i < n; i++) {
        float on = r1.v[i * 4 + 3] > .85 && g.v[i * 4 + 3] > .9 ? 1.f : 0.f;
        const float *p = &x.v[i * 3], *q = &y.v[i * 3];
        double l = (q[0] + q[1] + q[2]) / 3.;
        w.v[i] = on;
        for (int k = 0; k < 3; k++) { first.v[i * 8 + k] = on * p[k]; first.v[i * 8 + 3 + k] = on * q[k]; }
        first.v[i * 8 + 6] = on; first.v[i * 8 + 7] = float(on * l * l);
        for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) { xx.v[i * 9 + a * 3 + b] = on * p[a] * p[b]; xy.v[i * 9 + a * 3 + b] = on * p[a] * q[b]; }
    }
    first = blur(first, sigma, Zero); xx = blur(xx, sigma, Zero); xy = blur(xy, sigma, Zero);
    Plane co(W, H, 12);
    std::vector<char> good(n);
    bool any = false, all = true;
    for (size_t i = 0; i < n; i++) {
        const float* f = &first.v[i * 8];
        double t = f[6] + 1e-6, mx[3], my[3], c[3][3], d[3][3], trace = 0, ml = 0;
        const double lam = .006;
        for (int k = 0; k < 3; k++) { mx[k] = f[k] / t; my[k] = f[3 + k] / t; ml += my[k] / 3; }
        for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) {
            c[a][b] = xx.v[i * 9 + a * 3 + b] / t - mx[a] * mx[b] + (a == b ? lam : 0);
            d[a][b] = xy.v[i * 9 + a * 3 + b] / t - mx[a] * my[b];
            if (a == b) trace += c[a][b];
        }
        double vg = std::sqrt(std::max((f[7] / t - ml * ml) / (trace / 3 + 1e-4), .05));
        vg = std::min(1.4, std::max(.6, vg));
        for (int a = 0; a < 3; a++) d[a][a] += lam * vg;
        solve3(c, d);
        float* o = &co.v[i * 12];
        for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) o[a * 3 + b] = float(d[a][b]);
        for (int b = 0; b < 3; b++) o[9 + b] = float(my[b] - mx[0] * d[0][b] - mx[1] * d[1][b] - mx[2] * d[2][b]);
        good[i] = t > .02;
        any |= good[i] != 0; all &= good[i] != 0;
    }
    if (any && !all) {              // far from the drawing: the nearest solved pixel's map
        Plane src = co;
        for (int py = 0; py < H; py++) for (int px = 0; px < W; px++) if (!good[size_t(py) * W + px]) {
            int best = W * W + H * H + 1, bx = 0, by = 0;
            for (int dy = 0; dy < H && dy * dy < best; dy++) for (int s = dy ? -1 : 1; s <= 1; s += 2) {
                int yy = py + s * dy;
                if (yy < 0 || yy >= H) continue;
                for (int dx = 0; dx < W && dx * dx + dy * dy < best; dx++) for (int xx_ : {px - dx, px + dx})
                    if (xx_ >= 0 && xx_ < W && good[size_t(yy) * W + xx_] && dx * dx + dy * dy < best) { best = dx * dx + dy * dy; bx = xx_; by = yy; }
            }
            std::copy_n(src.at(bx, by), 12, co.at(px, py));
        }
    }
    Plane cu = enlarge(co, false), x4 = straight(r4), o(r4.w, r4.h, 3);
    for (size_t i = 0, m = size_t(o.w) * o.h; i < m; i++) for (int b = 0; b < 3; b++) {
        const float *p = &x4.v[i * 3], *c = &cu.v[i * 12];
        o.v[i * 3 + b] = clamp01(double(p[0]) * c[b] + double(p[1]) * c[3 + b] + double(p[2]) * c[6 + b] + c[9 + b]);
    }
    // what the map left over, put back softly at the 3DS size
    Plane bw = blur(w, .6, Mirror);
    for (int pass = 0; pass < 2; pass++) {
        Plane q(o.w, o.h, 4), rest(W, H, 3);
        for (size_t i = 0, m = size_t(o.w) * o.h; i < m; i++) { float a = r4.v[i * 4 + 3]; for (int k = 0; k < 3; k++) q.v[i * 4 + k] = o.v[i * 3 + k] * a; q.v[i * 4 + 3] = a; }
        Plane e = straight(box(q, F));
        for (size_t i = 0; i < n * 3; i++) rest.v[i] = (y.v[i] - e.v[i]) * w.v[i / 3];
        rest = blur(rest, .6, Mirror);
        for (size_t i = 0; i < n * 3; i++) rest.v[i] = float(rest.v[i] / (bw.v[i / 3] + .15));
        rest = enlarge(rest, true);
        for (size_t i = 0; i < o.v.size(); i++) o.v[i] = clamp01(o.v[i] + .8 * rest.v[i]);
    }
    return o;
}

// the drawing's own black outline, wd finished pixels wide
void outline(Plane& o, const Plane& r4, int wd) {
    if (wd <= 0) return;
    Plane x4 = straight(r4);
    for (int y = 0; y < o.h; y++) for (int x = 0; x < o.w; x++) {
        int best = (wd + 1) * (wd + 1);
        for (int j = -wd; j <= wd; j++) for (int i = -wd; i <= wd; i++) {
            int X = x + i, Y = y + j;
            if (X >= 0 && Y >= 0 && X < o.w && Y < o.h && !(r4.at(X, Y)[3] > .5)) best = std::min(best, i * i + j * j);
        }
        const float* c = x4.at(x, y);
        double e = clamp01((wd - std::sqrt(double(best))) / 2), dark = clamp01((std::max(c[0], std::max(c[1], c[2])) - .06) / .22);
        for (int k = 0; k < 3; k++) o.at(x, y)[k] = float(o.at(x, y)[k] * (1 - e * (1 - dark)));
    }
}

// the soft shadow under the 3DS item pictures; sizes in 3DS pixels
void addShadow(Plane& r) {
    const double dx = .4 * kScale, dy = .72 * kScale, size = 1.075, strength = 1.35;
    int ix = int(dx), iy = int(dy);
    double fx = dx - ix, fy = dy - iy;
    Plane s(r.w, r.h, 1);
    auto a = [&](int x, int y) { return x < 0 || y < 0 ? 0. : double(r.at(x, y)[3]); };
    for (int y = 0; y < r.h; y++) for (int x = 0; x < r.w; x++)
        s.at(x, y)[0] = float((1 - fy) * ((1 - fx) * a(x - ix, y - iy) + fx * a(x - ix - 1, y - iy)) + fy * ((1 - fx) * a(x - ix, y - iy - 1) + fx * a(x - ix - 1, y - iy - 1)));
    s = blur(s, size * kScale, Mirror);
    for (size_t i = 0; i < s.v.size(); i++) { float& al = r.v[i * 4 + 3]; al = float(al + (1 - al) * (s.v[i] * strength)); }
}

// The 3DS picture itself, enlarged; used where the PC drawing has nothing.
Plane enlarged3ds(const Plane& g) {
    Plane u = enlarge(g, true);
    for (auto& v : u.v) v = clamp01(v);
    return crisp(smoothEdges(u));
}

// largest or smallest value within r pixels, both ways
Plane extreme(const Plane& a, int r, bool largest) {
    Plane t(a.w, a.h, 1), o(a.w, a.h, 1);
    for (int pass = 0; pass < 2; pass++) for (int y = 0; y < a.h; y++) for (int x = 0; x < a.w; x++) {
        const Plane& s = pass ? t : a;
        float m = s.at(x, y)[0];
        for (int i = -r; i <= r; i++) {
            int X = pass ? x : x + i, Y = pass ? y + i : y;
            if (X >= 0 && Y >= 0 && X < a.w && Y < a.h) m = largest ? std::max(m, s.at(X, Y)[0]) : std::min(m, s.at(X, Y)[0]);
        }
        (pass ? o : t).at(x, y)[0] = m;
    }
    return o;
}

// Dark marks that only the 3DS picture has (the leopard dress), laid over the drawing.
void darkMarks(Plane& o, const Plane& g, double top) {
    Plane c = straight(enlarged3ds(g)), l(o.w, o.h, 1);
    for (size_t i = 0; i < l.v.size(); i++) l.v[i] = (c.v[i * 3] + c.v[i * 3 + 1] + c.v[i * 3 + 2]) / 3;
    Plane ref = extreme(extreme(l, 9, true), 9, false);
    for (int y = 0; y < o.h; y++) for (int x = 0; x < o.w; x++) {
        double r = clamp01((l.at(x, y)[0] + .02) / (ref.at(x, y)[0] + .02));
        r = 1 - (1 - clamp01((r - .25) / .5)) * clamp01((double(y) / o.h - top) / .04);
        for (int k = 0; k < 3; k++) o.at(x, y)[k] = float(o.at(x, y)[k] * (.12 + .88 * r));
    }
}

}   // namespace

Image8 makePicture(const Recipe& r, const Image8& pc, const Image8& ds) {
    Plane g = premultiplied(ds), r4 = crisp(smoothEdges(warp(premultiplied(pc), r.m, ds.w, ds.h))), z(r4.w, r4.h, 4);
    size_t n = size_t(z.w) * z.h;
    if (r.mode == Recipe::Mask) {
        for (size_t i = 0; i < n; i++) z.v[i * 4 + 3] = r4.v[i * 4 + 3];
    } else {
        Plane o = recolour(r4, g, r.blur);
        if (r.marks > 0) darkMarks(o, g, r.marks);
        outline(o, r4, r.outline);
        if (r.mode == Recipe::Face) {           // outline and cut come from the 3DS picture
            Plane u = enlarged3ds(g), c = straight(u);
            for (size_t i = 0; i < n; i++) {
                double ua = u.v[i * 4 + 3], a = clamp01((ua - .5) * 2 + .5), w = ua > .5 ? clamp01((r4.v[i * 4 + 3] - .6) / .35) : 0;
                for (int k = 0; k < 3; k++) z.v[i * 4 + k] = float((o.v[i * 3 + k] * w + clamp01(c.v[i * 3 + k]) * (1 - w)) * a);
                z.v[i * 4 + 3] = float(a);
            }
        } else {
            for (size_t i = 0; i < n; i++) { float a = r4.v[i * 4 + 3]; for (int k = 0; k < 3; k++) z.v[i * 4 + k] = o.v[i * 3 + k] * a; z.v[i * 4 + 3] = a; }
            if (r.shadow) addShadow(z);
        }
    }
    for (auto& v : z.v) v = clamp01(v);
    Plane c = straight(z), under(ds.w, ds.h, 3);
    for (size_t i = 0, m = size_t(ds.w) * ds.h; i < m; i++) for (int k = 0; k < 3; k++) under.v[i * 3 + k] = ds.px[i * 4 + k] / 255.f;
    under = enlarge(under, true);
    Image8 out(z.w, z.h);
    for (size_t i = 0; i < n; i++) {
        uint8_t* p = &out.px[i * 4];
        p[3] = uint8_t(z.v[i * 4 + 3] * 255 + .5f);
        // colour under fully transparent pixels = the 3DS picture's own, so soft edges don't pick up black
        const float* q = p[3] <= 1 ? &under.v[i * 3] : &c.v[i * 3];
        for (int k = 0; k < 3; k++) p[k] = uint8_t(clamp01(q[k]) * 255 + .5f);
        if (p[3] <= 1) p[3] = 0;
    }
    return out;
}
