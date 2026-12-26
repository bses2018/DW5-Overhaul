"""The words of the main menu redrawn from clean outlines, sharp at any size.

The US disc has them 48 pixels high. The words share one typeface, and most letters occur several times, each time at another
fraction of a pixel. So every letter is described once by corners and curves (NODES: roughly where they are) and these are
fitted to all its copies on the disc. Then every word is set again: each letter at the place and in the width the disc has it, with the
soft shadow (or, for the highlighted words, the glow with the letters cut out) measured there too.
Nothing of the disc is kept here: the outlines are worked out from the player's own one, into build/letters.json.
  letters.py        fits, checks against the disc, writes build/letters_check.png"""
import functools
import json
import os
import sys
import time
from concurrent.futures import ProcessPoolExecutor
for v in ('OMP_NUM_THREADS', 'OPENBLAS_NUM_THREADS'):
    os.environ.setdefault(v, '1')               # the fits run side by side
import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
STORE = os.path.join(os.environ.get('DW5_HD') or os.environ['DW5_OUT'], 'letters.json')
W, H = 288, 48
ROWS = ['MUSOU MODE', 'FREE MODE', 'CHALLENGE MODE', 'CAMP', 'ENCYCLOPEDIA', 'OPTIONS', 'CONTINUE', 'LOAD ORIGINAL', 'LEGEND MODE',
        'DESTINY MODE', 'XTREME MODE', 'EDIT MODE']
EXTRA = 'QUIT GAME'                 # only the PC game has this one
INSTEAD = {7: 'EMPIRES'}            # LOAD ORIGINAL is never shown: its place in the menu starts Dynasty Warriors 5 Empires
# c corner; h, v smooth with a level or upright tangent; a smooth with a free one. In pixels of the disc.
NODES = {
    'A': 'c15.2,9.3 c18.6,8.6 c30.8,38.6 c24.6,38.6 c21.5,30.3 c9.8,30.3 c7.5,38.6 c2.8,38.6|c15.9,15.7 c10.8,27.6 c20.8,27.6',
    'C': 'c28.5,11.3 c27.5,15 h19,10.7 v9.5,23.8 h19.2,36.1 c28.6,31.7 c29.4,35.6 h17.8,38.9 v3.2,23.8 h18.6,8',
    'D': 'c3.1,9.3 h15.6,9.1 v29.6,23.2 h13,38.6 c3.1,38.6|c8.6,11.4 c8.6,35.6 h13,35.6 v23.9,23 h13,11.1',
    'E': 'c2.9,9.3 c24,8.9 c24,11.9 c8.4,11.9 c8.4,21.6 c22.6,21.2 c22.6,24.7 c8.4,24.3 c8.4,35.6 c25,35.2 c25,38.5 c2.9,38.5',
    'F': 'c3,9.3 c23.9,8.7 c23.9,11.9 c8.4,11.9 c8.4,21.6 c22.6,21.2 c22.3,24.7 c8.4,24.3 c8.8,38.7 c3,38.7',
    'G': 'c24.7,11.1 c23.9,14.9 h15.9,10.7 v7.8,24.3 h16.1,36.8 c20.9,35.4 c20.9,25.9 c14.5,25.9 c14.5,22.8 c25.2,22.8 c25.2,37.4 '
         'h15.9,39.2 v3,24.3 h15.9,8',
    'H': 'c3,8.8 c8.8,8.6 c8.8,22.3 c21.6,22.3 c21.6,8.8 c27.3,8.6 c27.3,38.7 c21.6,38.7 c21.6,25 c8.8,25 c8.8,38.7 c3,38.7',
    'I': 'c2.8,8.8 c9.6,8.6 c9.6,38.7 c2.8,38.7',
    'L': 'c2.9,9 c8.1,8.4 c8.1,35.8 c22.2,35.2 c22.2,38.6 c2.9,38.6',
    'M': 'c3.1,8.9 c7,8.1 c18.4,27.6 c28.4,8.8 c33,8.2 c33,38.7 c27.5,38.7 c28,17 c17.7,34.5 c16.4,34.5 c6.3,17.2 c6.9,38.7 c3.1,38.7',
    'N': 'c3.4,8.8 c7.2,8.4 c24.9,29.9 c24.7,8.9 c28.8,8.4 c28.6,38.6 c24.9,38.6 c6.9,15.9 c7,38.6 c3,38.6',
    'O': 'h18,7.9 v33.4,23.6 h18,39.4 v2.8,23.6|h18,10.9 v8.9,23.6 h18,36.6 v27.3,23.6',
    'P': 'c3,8.6 h16.4,8.6 v28.2,17 h15.9,26.8 c8.5,26.5 c8.8,38.6 c2.8,38.6|c8.5,11.3 c8.5,23.8 h13.9,23.8 v22.2,17.2 h14.4,11.1',
    'R': 'c3,9.2 h17.2,9 v25.9,16.2 c18,24.3 c29.1,38.6 c22.2,38.6 c12.6,24.6 c8.4,24.6 c8.4,38.6 c3,38.6|'
         'c8.3,11.5 c8.3,22.3 h12.6,22.3 v20.8,16.4 h14.7,11.4',
    'S': 'c23.1,11 c22.5,15.7 h13.8,10.4 v7.9,15 a14.6,20.3 v25.1,30.4 h13.8,39.3 c2.8,35.6 c4,31.1 h13.6,36.7 v20.5,31.4 a13.1,25.6 '
         'v3.2,16.2 h13.8,7.9',
    'T': 'c3,8.7 c29.8,8.5 c29.6,11.8 c19,11.5 c19.4,38.6 c13.1,38.6 c13.6,11.5 c3.1,11.8',
    'U': 'c2.7,9.2 c8.7,8.7 v8.4,25.8 h16,35.7 v24.6,25.3 c24.4,9.2 c28.4,9 v28,25.3 h15.5,39 v3.2,24.8',
    'X': 'c4.1,9.4 c9.9,8.6 c16,19.3 c22,9.4 c26.6,8.6 c17.8,22.5 c27.9,38.3 c22.4,38.8 c15,26.3 c7.2,38.5 c3,38.7 c13.2,23.3',
    'Y': 'c3.1,9.4 c8.3,8.6 c16,22.6 c22.7,9.4 c26.7,8.7 c17.4,26.3 c17.8,38.6 c12.7,38.6 c13,26.3'}
TAIL = [[(14.5, 31), (19.5, 30), (32, 41.6), (25.5, 42)]]   # makes a Q of an O; the disc has none in this type
HOLD = .02
NATURAL = {'G': 1 / .85, 'L': 1 / .85}                      # their first copies stand in a squeezed word


# ---- drawing ------------------------------------------------------------------------
@functools.lru_cache(8)
def basis(n):
    t = np.linspace(0, 1, n + 1)[:-1, None]
    return np.hstack([(1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t * t * (1 - t), t ** 3])


class Glyph:
    """A letter: numbers for the fit <-> its curves."""

    def __init__(self, ch):
        self.loops = [[(t[0], *map(float, t[1:].split(','))) for t in loop.split()] for loop in NODES[ch].split('|')]
        p, self.pull, self.at = [], [], []  # pull: how hard a number is held where it began

        def add(v, hold):
            p.append(v)
            self.pull.append(hold)
            return len(p) - 1
        for loop in self.loops:
            at = [{'xy': (add(x, 0), add(y, 0))} for _, x, y in loop]
            for k, (t, x, y) in enumerate(loop):
                d, (_, ax, ay), (_, bx, by) = at[k], loop[k - 1], loop[(k + 1) % len(loop)]
                if t == 'a':
                    d['angle'] = add(np.arctan2(by - ay, bx - ax), .02)
                if t != 'c':
                    way = {'h': lambda u, v: abs(u - x), 'v': lambda u, v: abs(v - y), 'a': lambda u, v: np.hypot(u - x, v - y) * .6}[t]
                    d['in'], d['out'] = (add(max(way(*q) * .55, .3), .04) for q in ((ax, ay), (bx, by)))
                    d['sign'] = np.sign(bx - ax) if t == 'h' else np.sign(by - ay)
                n = (k + 1) % len(loop)
                if t == 'c' == loop[n][0]:     # a straight side, which may be a little hollow: strokes widen at their ends
                    side = np.hypot(bx - x, by - y)
                    d['bow'] = add(0, .05 if side > 9 else 1.2), add(.33, 1)
                elif t == 'c':
                    d['cout'] = add((bx - x) * .35, .06), add((by - y) * .35, .06)
                elif loop[n][0] == 'c':
                    at[n]['cin'] = add((x - bx) * .35, .06), add((y - by) * .35, .06)
            self.at.append(at)
        self.start, self.pull = np.array(p, float), np.array(self.pull)

    def curves(self, p):
        out = []
        for loop, at in zip(self.loops, self.at):
            def way(k):
                t, d = loop[k][0], at[k]
                if t == 'a':
                    return np.array([np.cos(p[d['angle']]), np.sin(p[d['angle']])])
                return np.array([d['sign'], 0.] if t == 'h' else [0., d['sign']])
            segments = []
            for k in range(len(loop)):
                n = (k + 1) % len(loop)
                a, b = p[list(at[k]['xy'])], p[list(at[n]['xy'])]
                if 'bow' in at[k]:
                    bow, h = p[list(at[k]['bow'])]
                    v, h = b - a, np.clip(h, .03, .45)
                    side = np.array([-v[1], v[0]]) / max(np.hypot(*v), 1e-6) * bow
                    c, d = a + v * h + side, b - v * h + side
                else:
                    c = a + (p[list(at[k]['cout'])] if loop[k][0] == 'c' else way(k) * abs(p[at[k]['out']]))
                    d = b + (p[list(at[n]['cin'])] if loop[n][0] == 'c' else -way(n) * abs(p[at[n]['in']]))
                segments.append([a, c, d, b])
            out.append(np.array(segments))
        return out


def cover(curves, w, h, x=0, sx=1, y=0, sy=1, sub=6, fine=16):
    """How much of each pixel lies inside: exact across, in sub rows a pixel."""
    rows, edge = (np.arange(h * sub) + .5) / sub, np.arange(w + 1)
    sums = np.zeros((h * sub, w))
    for c in curves:
        a = (basis(fine) @ c).reshape(-1, 2) * [sx, sy] + [x, y]
        b = np.roll(a, -1, 0)
        up = (a[:, 1] <= rows[:, None]) & (b[:, 1] > rows[:, None])
        down = (b[:, 1] <= rows[:, None]) & (a[:, 1] > rows[:, None])
        j, i = np.nonzero(up | down)
        at = a[i, 0] + (rows[j] - a[i, 1]) * (b[i, 0] - a[i, 0]) / (b[i, 1] - a[i, 1])
        np.add.at(sums, j, np.clip(edge[None, 1:] - at[:, None], 0, 1) * np.where(down[j, i], 1., -1.)[:, None])
    return np.abs(sums).reshape(h, sub, w).mean(1)


@functools.lru_cache(64)
def spread(n, sigma):
    x = np.arange(n)
    k = np.exp(-.5 * ((x[:, None] - x[None]) / sigma) ** 2)
    return k / np.exp(-.5 * (np.arange(-n, n + 1) / sigma) ** 2).sum()


def blur(a, sigma):
    return spread(a.shape[0], sigma) @ a @ spread(a.shape[1], sigma)


def soft(s, g, k):
    return blur(s, abs(g[0]) * k) * g[1] + blur(s, abs(g[2]) * k) * g[3]


# ---- reading the disc -----------------------------------------------------------------
def disc(part):
    from disc_art import us
    return np.asarray(us(40, part), np.float64)


def ink(r):
    a = disc(5)[r * H:r * H + H]
    return np.clip(a[..., 0] * a[..., 3] / 255 / 248, 0, 1)     # white letters on a black shadow


def spans(b):
    x = np.nonzero(np.diff(np.pad(b.max(0) > .45, 1).astype(int)))[0]
    return list(zip(x[::2].tolist(), x[1::2].tolist()))


def ends(c):
    p = c.max(0)
    n = np.nonzero(p > .5)[0]
    a, b = n[0], n[-1]
    return a - (p[a - 1] if a else 0) / p[a], b + 1 + (p[b + 1] if b + 1 < len(p) else 0) / p[b]


def copies(ch):
    """(picture of the letter with some air, where the letter is in it)"""
    out = []
    for r, words in enumerate(ROWS):
        b, t = ink(r), words.replace(' ', '')
        o = spans(b)
        if len(o) != len(t):
            continue                                        # touching letters
        for i, (x, y) in enumerate(o):
            if t[i] == ch:
                left = max((o[i - 1][1] + x) // 2 if i else 0, x - 3)
                right = min((y + o[i + 1][0] + 1) // 2 if i + 1 < len(o) else W, y + 3)
                out.append((b[:, left:right], x - left, y - left))
    return out


# ---- the fit --------------------------------------------------------------------------
def solve(f, start, **kw):
    from scipy.optimize import least_squares
    if 'jac' not in kw:
        kw['diff_step'] = 2e-3
    return least_squares(f, start, **kw).x


def fit_letter(ch):
    c = copies(ch)[:7]
    g, n = Glyph(ch), len(NODES[ch]) and len(Glyph(ch).start)
    x0, x1 = ends(c[0][0])
    where = []
    for b, *_ in c:
        a, e = ends(b)
        where += [a - 3 * (e - a) / (x1 - x0), (e - a) / (x1 - x0), 0.]
    start = np.r_[g.start, where]

    def miss(p):
        cu = g.curves(p[:n])
        r = [(cover(cu, b.shape[1], H, *p[n + 3 * i:n + 3 * i + 3]) - b)[:, x:y].ravel() for i, (b, x, y) in enumerate(c)]
        return np.concatenate(r + [(p[:n] - g.start) * g.pull, (p[n:n + 3] - start[n:n + 3]) * 5])
    p = solve(miss, start, loss='soft_l1', f_scale=.08, max_nfev=25, x_scale=np.r_[np.ones(n), np.tile([1, .05, 1], len(c))])
    return ch, p[:n].tolist()


def reach(cu):
    x = np.concatenate([(basis(16) @ c).reshape(-1, 2)[:, 0] for c in cu])
    return x.min(), x.max()


def words_of(r):
    """(letters, from, to) of the words of a row"""
    b, parts = ink(r), ROWS[r].split(' ')
    o = spans(b)
    gaps = sorted(range(1, len(o)), key=lambda i: o[i][0] - o[i - 1][1])[-(len(parts) - 1):] if len(parts) > 1 else []
    cut = [0] + sorted(gaps) + [len(o)]
    return b, [(t, o[i][0], o[j - 1][1]) for t, i, j in zip(parts, cut, cut[1:])]


def set_word(t, b, x0, x1, curves, free=None):
    """Where the letters of a word stand: x, width, y of each. free: a letter whose outline is fitted at the same time."""
    size = {c: reach(curves[c]) for c in set(t)}
    gap = 1.
    usual = np.array([NATURAL.get(c, 1) for c in t])
    s = (x1 - x0 - gap * (len(t) - 1)) / sum((size[c][1] - size[c][0]) * n for c, n in zip(t, usual))
    p, x = [], x0
    for c, n in zip(t, usual):
        p += [x - size[c][0] * s * n, s * n, 0.]
        x += (size[c][1] - size[c][0]) * s * n + gap
    apart = [o for o in spans(b) if x0 <= o[0] < x1]
    if len(apart) == len(t):
        p = []
        for c, (x, y) in zip(t, apart):
            w = (y - x - .5) / (size[c][1] - size[c][0])
            p += [x + .25 - size[c][0] * w, w, 0.]
    g = Glyph(free) if free else None
    if g:                                                   # its place and the letter's outline say the same: without a hold both wander
        g.pull = np.maximum(g.pull, HOLD)
    m = 3 * len(t)
    start = np.r_[p, g.start if g else []]

    air, wide = 4, x1 - x0 + 8

    def one(i, p, cu):                                      # one letter, drawn only where it is
        x, w, y = p[3 * i:3 * i + 3]
        a, e = reach(cu)
        left = max(0, min(int(x - x0 + air + a * w) - 1, wide - 4))
        n = max(1, min(int((e - a) * w) + 4, wide - left))
        out = np.zeros((H, wide))
        out[:, left:left + n] = cover(cu, n, H, x - x0 + air - left, w, y)
        return out
    field = np.zeros((H, wide))
    u, v = max(0, x0 - air), min(W, x1 + air)
    field[:, u - x0 + air:v - x0 + air] = b[:, u:v]
    edge = np.zeros(wide)
    edge[2:-2] = 1                                          # what lies further out may be the next word

    def shapes(p):
        return {**curves, free: g.curves(p[m:])} if g else curves

    def rest(p):
        w = p[1:m:3] / usual
        return np.r_[p[2:m:3] * .3, (w - np.median(w)) * (1 if len(apart) == len(t) else 3), (p[m:] - g.start) * g.pull if g else []]

    def miss(p):
        cu = shapes(p)
        s = sum(one(i, p, cu[c]) for i, c in enumerate(t))
        return np.r_[((np.minimum(s, 1) - field) * edge).ravel(), rest(p)]

    def slope(p):
        cu = shapes(p)
        alone = [one(i, p, cu[c]) for i, c in enumerate(t)]
        s = sum(alone)
        r0 = rest(p)
        J = np.zeros((s.size + len(r0), len(p)))
        for j in range(len(p)):
            q, h = p.copy(), 2e-3
            q[j] += h
            new = shapes(q) if j >= m else cu
            d = sum(one(i, q, new[t[i]]) - alone[i] for i in ([j // 3] if j < m else [i for i, c in enumerate(t) if c == free]))
            J[:s.size, j] = ((np.minimum(s + d, 1) - np.minimum(s, 1)) * edge).ravel() / h
            J[s.size:, j] = (rest(q) - r0) / h
        return J
    p = solve(miss, start, jac=slope, x_scale=np.r_[np.tile([1, .05, 1], len(t)), np.ones(len(start) - m)], max_nfev=40)
    return p[:m].reshape(-1, 3), p[m:]


def painted(s, g, k, glowing):
    if glowing:                                             # the light, with the letters taken out
        return np.clip(soft(s, g, k), 0, 1) * (1 - np.clip(blur(s, g[4] * k) * g[5] - g[6], 0, 1))
    return s + np.clip(soft(s, g, k), 0, 1) * (1 - s)


def fit_row(job):
    r, curves = job
    b, words = words_of(r)
    letters = [(c, *q) for t, x, y in words for c, q in zip(t, set_word(t, b, x, y, curves)[0].tolist())]
    s = drawn(letters, curves, 1)
    out = []
    for part, start, low, high in ((5, [2.5, .6, 4, .4], [.3, 0, .3, 0], [9, 3, 12, 3]),
                                   (6, [1.2, 1.5, 3, .5, .5, 1, .1], [.3, 0, .3, 0, .2, .3, 0], [6, 9, 9, 9, 3, 4, 2])):
        a = disc(part)[r * H:r * H + H, :, 3] / 255
        f = lambda g: (painted(s, g, 1, part == 6) - a)[2:-2, 2:-2].ravel()
        g = solve(f, start, bounds=(low, high))
        out.append((g.tolist(), float(np.sqrt((f(g) ** 2).mean()))))
    return letters, out, float(np.sqrt(((s - b) ** 2).mean()))


def drawn(letters, curves, k):
    s = np.zeros((round(H * k), round(W * k)))
    for c, x, w, y in letters:
        for q in (curves[c], TAILS) if c == 'Q' and len(curves[c]) < 3 else (curves[c],):
            a, b = reach(q)
            left, right = max(0, int((x + a * w) * k) - 1), min(s.shape[1], int((x + b * w) * k) + 3)
            s[:, left:right] += cover(q, right - left, s.shape[0], x * k - left, w * k, y * k, k, 8 if k > 1 else 6, 16 if k == 1 else 64)
    return np.minimum(s, 1)


def straight(points):
    p = np.array(points, float)
    q = np.roll(p, -1, 0)
    return np.stack([p, p + (q - p) / 3, q - (q - p) / 3, q], 1)


TAILS = [straight(t) for t in TAIL]


def outlines(shapes):
    c = {ch: Glyph(ch).curves(np.array(p)) for ch, p in shapes.items()}
    if 'O' in c:
        c['Q'] = c['O']
    return c


def extra(curves, words=EXTRA):
    """Words the disc has not, in the width those have that are not squeezed."""
    out, x = [], 10.
    for c in words:
        if c == ' ':
            x += 10
            continue
        w = NATURAL.get(c, 1)
        a, b = reach(curves[c])
        out.append((c, x - a * w, w, 0.))
        x += (b - a) * w + (1.2 if c in 'QA' else 3.2 if c in 'UIM' else 2.4)
    return out


@functools.lru_cache(1)
def fitted():
    if os.path.exists(STORE):
        d = json.load(open(STORE))
        if d.get('nodes') == json.loads(json.dumps([NODES, TAIL])):
            return d
    began = time.time()
    with ProcessPoolExecutor(3) as ex:
        shapes = dict(ex.map(fit_letter, sorted(set(NODES) - {'H'}, key=lambda c: -len(NODES[c]))))
        curves = outlines(shapes)
        print('letters %.0f s' % (time.time() - began))
        r = ROWS.index('CHALLENGE MODE')                    # the only H of the disc, between two letters that touch it
        b, words = words_of(r)
        shapes['H'] = set_word(*words[0][:1], b, *words[0][1:], {**curves, 'H': Glyph('H').curves(Glyph('H').start)}, 'H')[1].tolist()
        curves = outlines(shapes)
        rows = list(ex.map(fit_row, [(r, curves) for r in range(len(ROWS))]))
    print('fitted in %.0f s' % (time.time() - began))
    d = {'nodes': [NODES, TAIL], 'shapes': shapes, 'rows': [r[0] for r in rows], 'soft': [[p[0] for p in r[1]] for r in rows],
         'miss': [[r[2], *(p[1] for p in r[1])] for r in rows]}
    json.dump(d, open(STORE, 'w'))
    return d


def page(part, k):
    """The sheet with all words (part 5 plain, 6 highlighted), k times the size of the disc's, with one row more."""
    d = fitted()
    curves = outlines(d['shapes'])
    import relabel                                          # a Q as in the titles
    relabel.learned()
    curves['Q'] = relabel.curves()['Q']
    out = Image.new('RGBA', (round(W * k), round(H * k) * (len(ROWS) + 1)))
    middle = np.median([s[part - 5] for s in d['soft']], 0)
    for r, letters in enumerate(d['rows'] + [extra(curves)]):
        if r in INSTEAD:
            letters = extra(curves, INSTEAD[r])
        s = drawn(letters, curves, k)
        a = painted(s, d['soft'][r][part - 5] if r < len(ROWS) and r not in INSTEAD else middle, k, part == 6)
        c = np.full(a.shape, 248.) if part == 6 else 248 * s / np.maximum(a, 1e-6)
        out.paste(Image.fromarray(np.dstack([c, c, c, a * 255]).clip(0, 255).round().astype(np.uint8), 'RGBA'), (0, r * round(H * k)))
    return out


if __name__ == '__main__':
    if '-f' in sys.argv and os.path.exists(STORE):
        os.remove(STORE)
    d = fitted()
    for name, m in zip(ROWS, d['miss']):
        print('%-15s letters %.3f, with shadow %.3f, highlighted %.3f (root mean square, 1 = black to white)' % (name, *m))
    k = 3
    show = Image.new('RGBA', (W * k * 2, H * k * (len(ROWS) + 1) * 2), (92, 80, 76, 255))
    for i, part in enumerate((5, 6)):
        old = Image.fromarray(disc(part).astype(np.uint8), 'RGBA')
        for r in range(len(ROWS) + 1):
            cell = old.crop((0, r * H, W, r * H + H)).resize((W * k, H * k), Image.BICUBIC)
            show.alpha_composite(cell, (i * W * k, r * 2 * H * k))
        new = page(part, k)
        for r in range(len(ROWS) + 1):
            show.alpha_composite(new.crop((0, r * H * k, W * k, (r + 1) * H * k)), (i * W * k, (r * 2 + 1) * H * k))
    show.convert('RGB').save(os.path.join(HERE, '..', 'build', 'letters_check.png'))
