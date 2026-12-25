#!/usr/bin/env python3
"""Works out where each PC drawing sits on its 3DS picture and writes recipes/recipes.tsv.
Dev tool: needs both games' pictures as PNG files, writes numbers and names only.

  export_recipes.py --list manifest.csv --ds <folder of HASH.png> --pc <folder of PATH__WITH__.png> --out recipes/recipes.tsv
  --starts file.tsv   optional first guesses: hash, a b c d e f"""
import argparse, csv, os
import numpy as np, cv2
from multiprocessing import Pool
from PIL import Image
from scipy.optimize import minimize
from engine import *

ap = argparse.ArgumentParser(); [ap.add_argument('--' + n, required=n != 'starts') for n in ('list', 'ds', 'pc', 'out', 'starts')]; ap.add_argument('--only'); ap.add_argument('--jobs', type=int, default=6)
SMALL_BLUR = {'e_clo_0996', 'w_boo_0004', 'w_boo_0002'}     # large repeated shapes: a tighter colour map
MARKS = {'e_clo_0047': .4}                                  # the PC dress has no spots: they come from the 3DS picture
lap = lambda x: cv2.GaussianBlur(x, (0, 0), .7) - cv2.GaussianBlur(x, (0, 0), 3)
rgba = lambda p: np.asarray(Image.open(p).convert('RGBA'))
def sides(a, t):
    y, x = np.where(a >= t); return np.array([x.min(), y.min(), x.max() + 1, y.max() + 1]) if len(x) else np.zeros(4)
def fastwarp(P, M, f, N):
    A = np.float32([[M[0] * f, M[1] * f, M[2] * f + M[0] * f / 2 + M[1] * f / 2 - .5], [M[3] * f, M[4] * f, M[5] * f + M[3] * f / 2 + M[4] * f / 2 - .5]])
    return np.clip(cv2.warpAffine(P, A, (N[1] * f, N[0] * f), flags=cv2.INTER_CUBIC), 0, 1)
def fit(P, G, sh, mode, x0=None):
    H, W = G.shape[:2]; bx = lambda a: [sides(a, t) for t in (.5, .1)]; B0 = bx(G[..., 3]); b = sides(P[..., 3], .5)
    if x0 is None: g = sides(G[..., 3], .93); s = (g[2:] - g[:2]) / (b[2:] - b[:2]); x0 = [s[0], 0, g[0] - b[0] * s[0], 0, s[1], g[1] - b[1] * s[1]]
    x0 = np.array(x0, float); s = (x0[0], x0[4]); c = (b[:2] + b[2:]) / 2; sc = np.array([.05, .05, .8, .05, .05, .8])
    def M(v):
        m = x0.copy(); d = v * sc; m[0] += d[0] * s[0]; m[1] += d[1] * s[0]; m[3] += d[3] * s[1]; m[4] += d[4] * s[1]
        m[2] += d[2] - (d[0] * s[0] * c[0] + d[1] * s[0] * c[1]); m[5] += d[5] - (d[3] * s[1] * c[0] + d[4] * s[1] * c[1]); return m
    sol = G[..., 3] > .9; Lg = lap(G[..., :3].mean(2))
    def e(v):
        R = fastwarp(P, M(v), 2, (H, W)); R = box(shadow(R, 2) if sh else R, 2); al = np.abs(R[..., 3] - G[..., 3]).mean() * 8
        if mode == 'mask': return al
        m = sol & (R[..., 3] > .9); a = lap(R[..., :3].mean(2))[m]; q = Lg[m]; nc = (a * q).sum() / np.sqrt((a * a).sum() * (q * q).sum() + 1e-9)
        if mode == 'face': return (1 - nc) + .3 * (1 - m.sum() / sol.sum()) + .02 * np.abs(v).sum()
        return al + (1 - nc) * .6 + .02 * sum(np.maximum(0, np.abs(x - y) - 1).sum() for x, y in zip(bx(R[..., 3]), B0))
    v = np.zeros(6)
    for z in (1, .3): v = minimize(e, v, method='Powell', options=dict(maxfev=500, xtol=.02 * z, ftol=1e-4)).x
    return M(v)
def score(G, u):
    """outline overlap, drawing match, colour difference, largest side difference; all at the 3DS size"""
    f = box(pre(u), F); m = (f[..., 3] > .9) & (G[..., 3] > .9); iou = np.minimum(f[..., 3], G[..., 3]).sum() / np.maximum(f[..., 3], G[..., 3]).sum()
    a = lap(f[..., :3].mean(2))[m]; q = lap(G[..., :3].mean(2))[m]; nc = (a * q).sum() / np.sqrt((a * a).sum() * (q * q).sum() + 1e-12); col = np.abs(un(f) - un(G))[m].mean() * 255 if m.any() else 0
    return float(iou), float(nc), float(col), max(np.abs(sides(f[..., 3], t) - sides(G[..., 3], t)).max() for t in (.5, .1))
bad = lambda s: (1 - s[0]) / .05 + (1 - s[1]) / .03 + s[2] / 20 + 2 * max(0, s[3] - 1)
def job(a):
    r, start, o = a; h = r['hash']; G8 = rgba(f'{o.ds}/{h}.png'); G = pre(G8); p = r['pc_asset']; P = pre(rgba(f"{o.pc}/{p.replace('JackGame/Content/', '').replace('/', '__')}.png"))
    H, W = G.shape[:2]; item = '/item/' in r['source_file']; name = os.path.basename(r['source_file'])[:-4]
    mode = 'mask' if r['format'] in ('8', '11') else 'face' if '/Face/' in p else 'item'; sg = 1.7 if name in SMALL_BLUR else 4. if max(W, H) <= 32 else 2.2; best = None; mk = MARKS.get(name, 0)
    for sh in ((1,) if item else (0,) if mode != 'item' else (0, 1)):
        S = [fit(P, G, sh, mode, x) for x in ([None] if mode != 'face' else []) + ([start] if start is not None else [])] + ([start] if start is not None else [])
        for M in S:
            M = [float('%.5f' % v) for v in M]; wd = 0
            if mode == 'item':
                R4 = crisp(smooth_edges(warp(P, M, W, H))); c = recolour(R4, G, sg); c = dark_marks(c, G, mk) if mk else c; eb = None
                for w in (5, 4, 3, 2, 0):
                    Z = np.dstack([outline(c, R4, w) * R4[..., 3:], R4[..., 3]]).astype(np.float32); e = np.abs(box(shadow(Z, F) if sh else Z, F)[..., :3] - G[..., :3]).mean()
                    if eb is None or e < eb * .985: eb, wd = e, w
            u = render(mode, M, P, G8, wd, sh, sg, mk); s = score(G, u)
            if best is None or bad(s) < bad(best[1]): best = (M, s, wd, sh)
    M, s, wd, sh = best; return [h, r['format'], r['width'], r['height'], r['source_file'], r['texture'], p, P.shape[1], P.shape[0], mode, *('%.5f' % v for v in M), wd, sh, sg, mk], s
if __name__ == '__main__':
    o = ap.parse_args(); cv2.setNumThreads(1); R = [r for r in csv.DictReader(open(o.list)) if r['method'] == 'pc-asset' and (not o.only or o.only in r['hash'] + r['source_file'] + r['texture'])]
    S = {l.split('\t')[0]: list(map(float, l.split('\t')[1:])) for l in open(o.starts)} if o.starts else {}
    with Pool(o.jobs) as p: X = p.map(job, [(r, S.get(r['hash']), o) for r in R], 4)
    with open(o.out, 'w') as f:
        f.write('# hash\tformat\twidth\theight\t3ds_file\t3ds_texture\tpc_asset\tpc_width\tpc_height\tmode\ta\tb\tc\td\te\tf\toutline\tshadow\tblur\tmarks\n')
        for x, _ in X: f.write('\t'.join(map(str, x)) + '\n')
    V = np.array([s for _, s in X]); print(len(X), 'median', np.median(V, 0).round(3), 'worst', V.min(0).round(3)[:2], V.max(0).round(1)[2:]); print('sides', np.bincount(V[:, 3].astype(int)))
    for x, s in sorted(X, key=lambda z: -bad(z[1]))[:20]: print(x[4], x[5], x[9], 'overlap %.3f drawing %.3f colour %.1f side %d' % s)
