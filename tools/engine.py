"""Reference version of the picture engine (src/engine.cpp does the same sums).
All pictures: float32, premultiplied RGBA, 0..1, top row first."""
import numpy as np, cv2
from scipy.ndimage import distance_transform_edt

SHADOW = dict(dx=.4, dy=.72, s=1.075, o=1.35)      # soft shadow of the 3DS item pictures, in 3DS pixels
F = 4                                               # finished size : 3DS size

def pre(a):
    a = a.astype(np.float32) / 255; a = a.copy(); a[..., :3] *= a[..., 3:]; return a
def un(a): return a[..., :3] / np.maximum(a[..., 3:], 1e-3)
def box(a, s):
    h, w = a.shape[:2]; return a.reshape(h // s, s, w // s, s, -1).mean((1, 3))
def blur(a, s, border=cv2.BORDER_CONSTANT): return cv2.GaussianBlur(a, (0, 0), s, borderType=border)

def _cubic(t, a=-.75):
    t = np.abs(t); return np.where(t <= 1, ((a + 2) * t - (a + 3)) * t * t + 1, np.where(t < 2, ((a * t - 5 * a) * t + 8 * a) * t - 4 * a, 0))
def warp(P, M, W, H, f=F):
    """M: PC pixels -> 3DS pixels (2x3, corner of the picture = 0,0). Output W*f x H*f."""
    a, b, c, d, e, g = [float(v) for v in M]; det = a * e - b * d
    k = max(1, int(1 / (f * np.sqrt(abs(det))) + .5))
    if k > 1:                                       # far larger than needed: whole-number reduction first
        h, w = P.shape[0] // k * k, P.shape[1] // k * k; P = box(P[:h, :w], k); a, b, d, e = a * k, b * k, d * k, e * k; det *= k * k
    y, x = np.mgrid[0:H * f, 0:W * f]; X = (x + .5) / f - c; Y = (y + .5) / f - g
    u = (e * X - b * Y) / det - .5; v = (a * Y - d * X) / det - .5
    iu, iv = np.floor(u).astype(int), np.floor(v).astype(int); fu, fv = u - iu, v - iv
    Q = np.pad(P, ((3, 3), (3, 3), (0, 0))).astype(np.float64); h, w = P.shape[:2]; out = np.zeros((H * f, W * f, 4))
    for j in range(-1, 3):
        wy = _cubic(fv - j); yy = np.clip(iv + j, -2, h + 1) + 3
        for i in range(-1, 3): out += (wy * _cubic(fu - i))[..., None] * Q[yy, np.clip(iu + i, -2, w + 1) + 3]
    return np.clip(out, 0, 1).astype(np.float32)

def shadow(R, f, p=SHADOW):
    a = R[..., 3]; h, w = a.shape; dx, dy = p['dx'] * f, p['dy'] * f; ix, iy = int(np.floor(dx)), int(np.floor(dy)); fx, fy = dx - ix, dy - iy
    A = lambda m, n: np.pad(a, ((m, 0), (n, 0)))[:h, :w]
    s = (1 - fy) * ((1 - fx) * A(iy, ix) + fx * A(iy, ix + 1)) + fy * ((1 - fx) * A(iy + 1, ix) + fx * A(iy + 1, ix + 1))
    s = blur(s.astype(np.float32), p['s'] * f, cv2.BORDER_REFLECT_101) * p['o']; o = R.copy(); o[..., 3] = a + (1 - a) * s; return o

def local_map(R1, G, sg):
    """3DS colour = A * PC colour + b, solved around every 3DS pixel -> H,W,12"""
    H, W = G.shape[:2]; x = un(R1).astype(np.float64); y = un(G).astype(np.float64); w = ((R1[..., 3] > .85) & (G[..., 3] > .9)).astype(np.float64)
    B = lambda a: blur(a, sg); tw = B(w) + 1e-6
    mx = np.stack([B(w * x[..., i]) for i in range(3)], -1) / tw[..., None]; my = np.stack([B(w * y[..., i]) for i in range(3)], -1) / tw[..., None]
    XX = np.stack([B(w * x[..., i] * x[..., j]) for i in range(3) for j in range(3)], -1).reshape(H, W, 3, 3) / tw[..., None, None]
    XY = np.stack([B(w * x[..., i] * y[..., j]) for i in range(3) for j in range(3)], -1).reshape(H, W, 3, 3) / tw[..., None, None]
    lam = .006; C = XX - mx[..., :, None] * mx[..., None, :] + np.eye(3) * lam; D = XY - mx[..., :, None] * my[..., None, :]
    vg = np.sqrt(np.maximum((B(w * y.mean(2) ** 2) / tw - my.mean(2) ** 2) / (np.trace(C, axis1=2, axis2=3) / 3 + 1e-4), .05)).clip(.6, 1.4)
    A = np.linalg.solve(C, D + np.eye(3) * lam * vg[..., None, None]); b = my - np.einsum('hwi,hwij->hwj', mx, A)
    co = np.dstack([A.reshape(H, W, 9), b]); good = tw > .02
    if not good.all() and good.any():
        i = distance_transform_edt(~good, return_distances=False, return_indices=True); co = co[i[0], i[1]]
    return co, x, y, w

def up(a, how): return cv2.resize(a.astype(np.float32), None, fx=F, fy=F, interpolation=how) if a.ndim == 2 or a.shape[2] <= 4 else np.dstack([up(a[..., i], how) for i in range(a.shape[2])])

def recolour(R4, G, sg):
    H, W = G.shape[:2]; R1 = box(R4, F); co, x, y, w = local_map(R1, G, sg); cu = up(co, cv2.INTER_LINEAR); x4 = un(R4)
    o = np.clip(np.einsum('hwi,hwij->hwj', x4, cu[..., :9].reshape(H * F, W * F, 3, 3)) + cu[..., 9:], 0, 1)
    bw = blur(w, .6, cv2.BORDER_REFLECT_101)[..., None] + .15
    for _ in range(2):                              # what the map left over, put back softly at the 3DS size
        e1 = box(np.dstack([o * R4[..., 3:], R4[..., 3]]), F); rs = blur((y - un(e1)) * w[..., None], .6, cv2.BORDER_REFLECT_101) / bw
        o = np.clip(o + .8 * up(rs, cv2.INTER_CUBIC), 0, 1)
    return o

def outline(o, R4, wd):
    """the drawing's own black outline, wd finished pixels wide"""
    if not wd: return o
    m = R4[..., 3] > .5; d = distance_transform_edt(m) if not m.all() else np.full(m.shape, 1e3); dk = np.clip((un(R4).max(2) - .06) / .22, 0, 1); e = np.clip((wd - d) / 2, 0, 1)
    return o * (1 - e * (1 - dk))[..., None]

def smooth_edges(R, n=4, s=2.5, sg=2.):
    """takes the stair steps out of enlarged lines: averages along the direction of each line, never across it"""
    H, W = R.shape[:2]; gx = np.zeros_like(R); gy = np.zeros_like(R); gx[:, 1:-1] = (R[:, 2:] - R[:, :-2]) / 2; gy[1:-1] = (R[2:] - R[:-2]) / 2
    q = np.dstack([(gx * gx).sum(2), (gx * gy).sum(2), (gy * gy).sum(2)]); E, Q, G = cv2.split(blur(q, sg, cv2.BORDER_REFLECT_101).astype(np.float64))
    d = np.sqrt((E - G) ** 2 + 4 * Q * Q); l1, l2 = (E + G + d) / 2, (E + G - d) / 2
    tx, ty = np.where(E >= G, -2 * Q, -(G - E + d)), np.where(E >= G, E - G + d, 2 * Q)   # along the line
    m = np.hypot(tx, ty); ok = m > 1e-9; tx = np.where(ok, tx / np.maximum(m, 1e-9), 0); ty = np.where(ok, ty / np.maximum(m, 1e-9), 0)
    c = ((l1 - l2) / (l1 + l2 + 1e-4)) ** 2; y, x = np.mgrid[0:H, 0:W].astype(np.float64); out = R.astype(np.float64).copy(); tot = 1.
    for i in range(1, n + 1):
        w = np.exp(-i * i / (2 * s * s))
        for sgn in (-1, 1): out += w * bilinear(R, x + sgn * i * c * tx, y + sgn * i * c * ty); tot += w
    return (out / tot).astype(np.float32)
def bilinear(R, x, y):
    H, W = R.shape[:2]; x = np.clip(x, 0, W - 1); y = np.clip(y, 0, H - 1); i = np.minimum(x.astype(int), W - 2); j = np.minimum(y.astype(int), H - 2); fx, fy = (x - i)[..., None], (y - j)[..., None]
    return (1 - fy) * ((1 - fx) * R[j, i] + fx * R[j, i + 1]) + fy * ((1 - fx) * R[j + 1, i] + fx * R[j + 1, i + 1])
def crisp(R, k=2., s=1.5):
    """sharpens without halos: never goes past the brightest or darkest neighbour"""
    e = np.ones((3, 3), np.uint8); B = cv2.BORDER_REFLECT_101; u = np.clip(R + k * (R - blur(R, s, B)), cv2.erode(R, e, borderType=B), cv2.dilate(R, e, borderType=B)); u[..., :3] = np.minimum(u[..., :3], u[..., 3:]); return u

def enlarge(G):
    """the 3DS picture itself, enlarged; used where the PC drawing has nothing"""
    return crisp(smooth_edges(np.clip(up(G, cv2.INTER_CUBIC), 0, 1)))
def hidden(u, G8):
    """colour under fully transparent pixels = the 3DS picture's own, so soft edges don't pick up black"""
    m = u[..., 3] <= 1; c = np.clip(up(G8[..., :3].astype(np.float32) / 255, cv2.INTER_CUBIC), 0, 1); u[m, :3] = (c[m] * 255 + .5).astype(np.uint8); u[m, 3] = 0; return u

def dark_marks(o, G, top):
    """dark marks that only the 3DS picture has (the leopard dress), laid over the drawing from `top` (share of the height) down"""
    l = un(enlarge(G)).mean(2); k = np.ones((19, 19), np.uint8); ref = cv2.erode(cv2.dilate(l, k), k); r = np.clip((l + .02) / (ref + .02), 0, 1)
    y = np.arange(len(l))[:, None] / len(l); r = 1 - (1 - np.clip((r - .25) / .5, 0, 1)) * np.clip((y - top) / .04, 0, 1); return o * (.12 + .88 * r[..., None])
def render(mode, M, P, G8, wd, sh, sg, marks=0):
    """-> finished picture, uint8 RGBA straight. mode: item, face, mask"""
    G = pre(G8); H, W = G.shape[:2]; R4 = crisp(smooth_edges(warp(P, M, W, H)))
    if mode == 'mask': Z = np.dstack([np.zeros((H * F, W * F, 3), np.float32), R4[..., 3]])
    else:
        o = recolour(R4, G, sg); o = outline(dark_marks(o, G, marks) if marks else o, R4, wd)
        if mode == 'face':                          # outline and cut come from the 3DS picture
            U = enlarge(G); a = np.clip((U[..., 3:] - .5) * 2 + .5, 0, 1); w = np.clip((R4[..., 3:] - .6) / .35, 0, 1) * (U[..., 3:] > .5)
            Z = np.dstack([(o * w + np.clip(un(U), 0, 1) * (1 - w)) * a, a])
        else:
            Z = np.dstack([o * R4[..., 3:], R4[..., 3]]).astype(np.float32); Z = shadow(Z, F) if sh else Z
    Z = np.clip(Z, 0, 1); return hidden((np.dstack([np.clip(un(Z), 0, 1), Z[..., 3]]) * 255 + .5).astype(np.uint8), G8)
