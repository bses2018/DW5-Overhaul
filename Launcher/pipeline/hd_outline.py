"""The last step of hd_labels.py: battle titles, officers' names and verdicts, in typefaces that are not in letters.py. The upscaler leaves
their edges soft and a little beside the original's. A pixel at the edge of a letter says how much of it the letter covers: the
upscale's outline is moved until it covers every pixel of the disc's picture by just that much, and painted anew in the disc's colours.

hd_labels.py lays the enlarged pictures of these words into hd_cache/plain and never into hd. Here they are taken from there, one after the
other: the finished one goes to hd, then its plain one is thrown away. So a run that was stopped goes on where it was, and nothing is
ever made from its own result. Alone (goes on with what lies in plain):
  python hd_outline.py"""
import os, struct, sys, time, zlib
import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter, maximum_filter
import build_textures as bt
import disc_art as da
import hd_run as R
from dw5fmt import *
from textures import *

PLAIN = os.path.join(R.ROOT, 'hd_cache', 'plain')
K = 6  # the disc's pictures are 1.5 times as small as the PC's, and these are enlarged 4 times


def jobs():
    """[(file, kind, entry on the disc, part, number)], every picture once."""
    want = [((2160, k), 'verdict', 37, None, k) for k in range(1, 242, 2)]
    want += [((2157, k), 'rim', 32, None, k) for k in range(0, 148, 2)]  # those between stand on smoke: the upscale is better
    want += [((2168, k), 'brown', 63, None, k) for k in range(1, 36, 2)]
    for i in range(48):
        for e, p, disc, part in ((4, 18, 43, 16), (5, 8, 44, 9), (8, 10, 47, 10), (10, 7, 51, 7), (15, 63, 64, 65)):
            want.append(((e, p + i), 'brown' if e == 10 else 'brush', disc, part + i, 0))
    want += [((10, 55 + i), 'brown', 51, 55 + i, 0) for i in range(34)]
    packs, out = {}, {}
    for (e, p), *how in want:
        if e not in packs:
            with open(os.path.join(bt.OUT, 'entries_tex', '%04d.bin' % e), 'rb') as t:
                packs[e] = Pack(unpack(t.read()))
        x, y, w, h, _ = packs[e].at[p, 0]
        out.setdefault('%08x_%dx%d.dds' % (zlib.crc32(packs[e].data[x:y]), w, h), how)
    return [(n, *how) for n, how in out.items()]


# ---- outlines -----------------------------------------------------------------------
def up(a, k, how=Image.BICUBIC):
    return np.asarray(Image.fromarray(np.asarray(a, np.float32), 'F').resize((a.shape[1] * k, a.shape[0] * k), how))


def down(a, k):
    h, w = a.shape[:2]
    return a.reshape(h // k, k, w // k, k, -1).mean((1, 3)).reshape(h // k, w // k, *a.shape[2:])


def contours(u, k):
    """Where u passes 1/2, as closed lines of points in pixels of the small picture (letter on one side throughout)."""
    v = np.pad(u, 1, constant_values=0) - .5
    v[v == 0] = 1e-6
    h, w = v.shape
    s = v > 0
    ids = lambda y, x, d: (y * w + x) * 2 + d  # crossing on the side to the right (0) or below (1) of a sample
    nxt = {}
    ys, xs = np.nonzero((s[:-1, :-1] != s[:-1, 1:]) | (s[:-1, :-1] != s[1:, :-1]) | (s[1:, 1:] != s[1:, :-1]) | (s[1:, 1:] != s[:-1, 1:]))
    for y, x in zip(ys.tolist(), xs.tolist()):
        a, b, c, d = s[y, x], s[y, x + 1], s[y + 1, x + 1], s[y + 1, x]
        sides = [(a, b, ids(y, x, 0)), (b, c, ids(y, x + 1, 1)), (c, d, ids(y + 1, x, 0)), (d, a, ids(y, x, 1))]
        out = [i for i, (p, q, _) in enumerate(sides) if p and not q]  # letter ends here, going clockwise
        inn = [i for i, (p, q, _) in enumerate(sides) if q and not p]
        if len(out) == 1:
            nxt[sides[out[0]][2]] = sides[inn[0]][2]
        else:
            mid = v[y:y + 2, x:x + 2].sum() > 0
            for i in out:
                nxt[sides[i][2]] = sides[(i + (1 if mid else -1)) % 4][2]
    lines = []
    while nxt:
        start, line = next(iter(nxt)), []
        i = start
        while i in nxt:
            line.append(i)
            i = nxt.pop(i)
        i = np.array(line)
        y, x, d = i // 2 // w, i // 2 % w, i % 2
        p, q = v[y, x], v[y + d, x + 1 - d]
        t = p / (p - q)
        lines.append(np.stack([(x - 1 + t * (1 - d) + .5) / k, (y - 1 + t * d + .5) / k], 1))
    return lines


def respaced(p, step):
    q = np.vstack([p, p[:1]])
    s = np.r_[0, np.cumsum(np.hypot(*np.diff(q, axis=0).T))]
    n = max(8, int(round(s[-1] / step)))
    t = np.arange(n) * s[-1] / n
    return np.stack([np.interp(t, s, q[:, 0]), np.interp(t, s, q[:, 1])], 1)


def covered(lines, w, h, parts=4):
    """How much of each pixel lies inside the lines: exact down the rows, in parts of an edge across."""
    p = np.vstack(lines)
    q = np.vstack([np.roll(l, -1, 0) for l in lines])
    p, q = p.copy(), q.copy()
    p[:, 1], q[:, 1] = np.clip(p[:, 1], 0, h - 1e-9), np.clip(q[:, 1], 0, h - 1e-9)
    lo, hi = np.minimum(p[:, 1], q[:, 1]), np.maximum(p[:, 1], q[:, 1])
    first = np.floor(lo).astype(int)
    n = np.floor(hi).astype(int) - first + 1
    i = np.repeat(np.arange(len(p)), n)
    row = first[i] + np.arange(len(i)) - np.repeat(np.cumsum(n) - n, n)
    dy = (q - p)[i, 1]
    flat = np.abs(dy) < 1e-12
    safe = np.where(flat, 1, dy)
    t0 = np.clip((row - p[i, 1]) / safe, 0, 1)
    t1 = np.clip((row + 1 - p[i, 1]) / safe, 0, 1)
    t0, t1 = np.minimum(t0, t1), np.maximum(t0, t1)
    part = np.where(flat, 0, (t1 - t0) * dy)[:, None] / parts * np.ones(parts)
    t = t0[:, None] + (t1 - t0)[:, None] * (np.arange(parts) + .5) / parts
    x = np.clip(p[i, 0][:, None] + (q - p)[i, 0][:, None] * t, 0, w - 1e-6)
    f = x - np.floor(x)
    at = (row[:, None] * (w + 2) + np.floor(x).astype(int)).ravel()
    part, f = part.ravel(), f.ravel()
    out = np.bincount(at, part * (1 - f), h * (w + 2)) + np.bincount(at + 1, part * f, h * (w + 2))
    a = np.cumsum(out.reshape(h, w + 2), 1)[:, :w]
    return a if a.sum() >= 0 else -a


def painted(lines, w, h, k):
    return np.clip(covered([p * k for p in lines], w * k, h * k, 12), 0, 1)


def settled(c, start, k, step=.2, calm=6., hold=.01, rounds=8, least=1.2, tiny=2):
    """The outline of a picture k times as large (the enlarged one: its curves and corners are right) moved, softly along the line, to
    where it covers every pixel by as much as c (0 to 1) says."""
    from scipy.sparse import coo_matrix, diags
    from scipy.sparse.linalg import spsolve
    h, w = c.shape
    lines = [respaced(p, step) for p in contours(start, k) if len(p) > tiny * k]
    if not lines:
        return []
    n = [len(p) for p in lines]
    o = np.r_[0, np.cumsum(n)]
    B = np.vstack(lines)
    I = np.arange(o[-1])
    nx, pv = I + 1, I - 1
    nx[o[1:] - 1], pv[o[:-1]] = o[:-1], o[1:] - 1
    tang = B[nx] - B[pv]
    tang /= np.maximum(np.hypot(*tang.T), 1e-6)[:, None]
    N = np.stack([tang[:, 1], -tang[:, 0]], 1)
    one, total = np.ones(o[-1]), np.zeros(o[-1])
    T = coo_matrix((np.concatenate([one, -one]), (np.concatenate([I, I]), np.concatenate([nx, I])))).tocsr()
    D = coo_matrix((np.concatenate([-2 * one, one, one]), (np.concatenate([I, I, I]), np.concatenate([I, pv, nx])))).tocsr()
    S = calm * (D.T @ D) + .02 * calm * (T.T @ T) + diags(one * hold)
    for it in range(rounds):
        P = B + N * total[:, None]
        e = P[nx] - P
        en = np.stack([e[:, 1], -e[:, 0]], 1)
        r, cc, v = [], [], []
        for t in (np.arange(3) + .5) / 3:
            q = P + e * t
            pix = np.clip(np.floor(q[:, 1]), 0, h - 1).astype(int) * w + np.clip(np.floor(q[:, 0]), 0, w - 1).astype(int)
            r += [pix, pix]
            cc += [I, nx]
            v += [(1 - t) * (en * N).sum(1) / 3, t * (en * N[nx]).sum(1) / 3]
        sign = 1 if (P[:, 0] * e[:, 1]).sum() > 0 else -1
        J = coo_matrix((np.concatenate(v) * sign, (np.concatenate(r), np.concatenate(cc))), (h * w, o[-1])).tocsr()
        res = (c - covered([P[o[i]:o[i + 1]] for i in range(len(n))], w, h)).ravel()
        total = total + np.clip(spsolve((J.T @ J + S).tocsc(), J.T @ res - S @ total), -.3, .3)
        total = np.clip(total, -least, least)
    P = B + N * total[:, None]
    return [P[o[i]:o[i + 1]] for i in range(len(n))]


# ---- a picture as letters on a ground -----------------------------------------------
def pre(im):
    a = np.asarray(im.convert('RGBA')).astype(np.float32) / 255
    a[..., :3] *= a[..., 3:]
    return a


def back(p):
    a = np.clip(p[..., 3:], 0, 1)
    rgb = np.where(a > 1 / 512, p[..., :3] / np.maximum(a, 1 / 512), 0)
    return Image.fromarray(np.round(np.clip(np.concatenate([rgb, a], -1), 0, 1) * 255).astype(np.uint8))


def fillin(a, known, sig):
    """a where it is known, its surroundings elsewhere."""
    out, left = np.zeros_like(a), np.ones(a.shape[:2])
    for s in sig:
        sg = s if isinstance(s, tuple) else (s, s)
        w = gaussian_filter(known.astype(np.float32), sg)
        v = np.stack([gaussian_filter(a[..., i] * known, sg) for i in range(4)], -1)
        t = np.clip(w / .12, 0, 1) * left
        out += v / np.maximum(w, 1e-6)[..., None] * t[..., None]
        left = left - t
    return out + left[..., None] * (a * known[..., None]).sum((0, 1)) / max(1, known.sum())


def larger(a, soft=0):
    return np.stack([up(gaussian_filter(a[..., i], soft) if soft else a[..., i], K) for i in range(4)], -1)


def share(o, f, g):
    """How much of f is in o, the rest being g."""
    d = f - g
    return np.clip(((o - g) * d).sum(-1) / np.maximum((d * d).sum(-1), 1e-3), 0, 1)


def close(c, s):
    """Letters are where the original has them; between them nothing of the enlarged one's."""
    near = up(maximum_filter((c > .12).astype(np.float32), 3), K, Image.BILINEAR)
    return s * np.clip(near * 2, 0, 1)


INK = [(1.2, 4), (2, 12), (3, 40)]  # the letters' colour changes from top to bottom more than along a line


def on_ground(us, big, kind, soft=.62):
    """Letters with a colour of their own on a soft ground (glow, rim): how much of a pixel is letter, the colour of the letters and the
    ground, each made larger in its own way. kind says which pixels are certainly letter, and which certainly not."""
    o, b = pre(us), pre(big)
    core, ground = kind(o)
    for r in range(2):
        fill, g = fillin(o, core, INK), fillin(o, ground, [.45, .8, 1.6, 4, 12])
        g = np.where(ground[..., None], o, g)
        c = share(o, fill, g)
        c = np.where(core, 1, np.where(ground, 0, c))
        F, G = larger(fill), larger(g, soft)
        s = close(c, share(b, F, G))
        q = down(s, K)
        if r == 0:
            core, ground = core | ((c > .93) & (q > .93)), ground | ((c < .06) & (q < .06))
    L = settled(c, gaussian_filter(s, .45), K, calm=60, tiny=4)
    m = painted(L, us.width, us.height, K)[..., None] if L else np.zeros(s.shape + (1,))
    return F * m + G * (1 - m)


def rimmed(us, big):
    """Dark letters with a rim of one colour whose outer edge is as sharp as the letters'."""
    o, b = pre(us), pre(big)
    a = o[..., 3]
    plain = o[..., :3] / np.maximum(a, 1e-3)[..., None]
    l = plain.mean(-1)
    light = (a > .9) & (l > .62)
    rim = np.median(plain[light], 0) if light.any() else np.array([.75, .7, .6])
    E = np.r_[rim, 1.].astype(np.float32)
    core = (a > .97) & (l < .26)
    fill = fillin(o, core, INK)
    fill /= np.maximum(fill[..., 3:], 1e-3)
    p = np.concatenate([plain, np.ones(a.shape + (1,))], -1)
    c = np.where(a < .2, 0, share(p, fill, np.broadcast_to(E, p.shape)))
    c = np.where(core, np.maximum(c, .97), c)
    F = larger(fill)
    bp = np.concatenate([b[..., :3] / np.maximum(b[..., 3:], .02), np.ones(b.shape[:2] + (1,))], -1)
    s = close(c, share(bp, F, np.broadcast_to(E, bp.shape)) * np.clip(b[..., 3] * 3 - 1, 0, 1))
    m = painted(settled(c, gaussian_filter(s, .45), K, calm=60), us.width, us.height, K)
    A = settled(a, gaussian_filter(up(a, K), 2.2), K, calm=60, tiny=5)
    A = np.maximum(painted(A, us.width, us.height, K), m)[..., None]
    m = m[..., None]
    return A * (F * m + E * (1 - m))


def brown(o):
    """Dark letters with a light rim."""
    l, a = o[..., :3].mean(-1) / np.maximum(o[..., 3], .01), o[..., 3]
    near = maximum_filter(((l < .42) & (a > .6)).astype(int), 3) > 0
    return (l < .30) & (a > .9), (~near) | (l > .60) | (a < .5)


def brush(o):
    """Officers' names: light, solid letters in a dark glow."""
    l, a = o[..., :3].mean(-1), o[..., 3]
    near = maximum_filter(((l > .5) & (a > .85)).astype(int), 3) > 0
    return (l > .62) & (a > .9), ~near


def verdict(us, whole):
    """White letters, their alpha is all there is."""
    c = np.asarray(us)[..., 3] / 255.
    if not c.any():
        return None
    h, w = c.shape
    a = np.asarray(whole).copy()
    s = a[:h * K, :w * K, 3] / 255.
    L = settled(c, gaussian_filter(s, .7), K, calm=100)
    a[:h * K, :w * K, 3] = np.round(painted(L, w, h, K) * 255)
    a[:h * K, :w * K, :3] = 255
    return Image.fromarray(a)


def redrawn(us, whole, kind):
    """us: the disc's picture; whole: the enlarged one of the PC, in which it stands at the top left. None: nothing to be seen in it."""
    w, h = us.size
    if whole.width < w * K or whole.height < h * K:
        raise ValueError('%s for %s' % (whole.size, us.size))
    if kind == 'verdict':
        return verdict(us, whole)
    if np.asarray(us)[..., 3].max() < 8:
        return None
    big, final = whole.crop((0, 0, w * K, h * K)), whole.copy()
    final.paste(back(rimmed(us, big) if kind == 'rim' else on_ground(us, big, {'brown': brown, 'brush': brush}[kind])), (0, 0))
    return final


# ---- the step ------------------------------------------------------------------------
def make(job):
    """One picture from plain to hd. What cannot be redrawn goes there as it is. Returns (file, what went wrong)."""
    import hd_labels as hd
    name, kind, e, part, n = job
    p, bad, new = os.path.join(PLAIN, name), None, None
    crc, w, h = int(name[:8], 16), *map(int, name[9:-4].split('x'))
    try:
        with Image.open(p) as t:
            whole = t.convert('RGBA')
        if whole.size != (w * 4, h * 4):
            raise ValueError('the plain one has %s' % (whole.size,))
        new = redrawn(da.us(e, part, n=n), whole, kind)
    except Exception as x:
        bad = '%s: %s: %s' % (name, type(x).__name__, str(x)[:300])
    if new:
        hd.save(new, crc, w, h)
    else:
        with open(p, 'rb') as t:
            hd.put(name, t.read())
    os.remove(p)
    return name, bad


def waiting():
    return {n for n in os.listdir(PLAIN) if n.endswith('.dds')} if os.path.isdir(PLAIN) else set()


def run(before=0.):
    """Everything that lies in plain. before: share of the labels that was finished before this step, for the launcher.
    Returns what went wrong."""
    for v in ('OMP_NUM_THREADS', 'OPENBLAS_NUM_THREADS'):  # for the processes that start now: each has one core
        os.environ.setdefault(v, '1')
    there, t = waiting(), time.time()
    todo, bad, i = [j for j in jobs() if j[0] in there], [], 0
    R.tell(work='outline', part=0, inside=before)
    with R.Pool(3) as pool:
        while i < len(todo):
            R.wait(os.path.dirname(PLAIN))
            R.room()
            t0, some = time.time(), todo[i:i + 6 * R.workers(3)]
            for _, b in pool.map(make, some):
                i += 1
                bad += [b] if b else []
                R.tell(work='outline', part=i / len(todo), inside=before + (1 - before) * i / len(todo))
            if i < len(todo):
                R.rest(time.time() - t0)
    print('outlines of %d pictures drawn, %.0f s' % (len(todo), time.time() - t), flush=True)
    return bad


if __name__ == '__main__':
    os.makedirs(os.path.join(R.ROOT, 'hd'), exist_ok=True)
    wrong = run()
    print('\n'.join(wrong[:20]))
    sys.exit(bool(wrong))
