"""The other words of the menus redrawn from the outlines of letters.py: the disc sets nearly all of them in the typeface of the main
menu, in other sizes, weights, colours and squeezed. Every row of a picture is taken apart into how much of each pixel is letter, the
colour of the letters (it changes from top to bottom) and what lies behind them (glow, shadow, a plate). The letters are set again from
the outlines, each where the disc has it; what lies behind is soft and only enlarged."""
import functools
import json
import os
import sys
import time
from concurrent.futures import ProcessPoolExecutor
for v in ('OMP_NUM_THREADS', 'OPENBLAS_NUM_THREADS'):
    os.environ.setdefault(v, '1')
import numpy as np
from PIL import Image
import letters as L
from scipy.optimize import least_squares
from scipy.ndimage import gaussian_filter, zoom

TOP, FOOT = 8.8, 38.6                          # capitals in the outlines: from, to


STORE = os.path.join(os.path.dirname(L.STORE), 'relabel.json')
# What the words of the main menu lack: roughly where the corners are (as in letters.py), and the words it is fitted to.
MORE = {
    'Q': 'h18,7.9 v33.4,23.6 h18,39.4 v2.8,23.6|h18,10.9 v8.9,23.6 h18,36.6 v27.3,23.6|c31.5,45 c24.5,44 c15.5,38 c21,36.5',
    'B': 'c3,9 h15.5,8.8 v25,15.5 c20.5,21.9 v26.8,29.8 h15,38.7 c3,38.6|c8.3,11.2 c8.3,21 h12.5,21 v19.6,16 h13.5,11.2|'
         'c8.3,24 c8.3,35.7 h13.5,35.7 v21.2,29.8 h13,24',
    'J': 'c10,8.8 c16.2,8.6 v16.2,27 h4.5,39.2 c-1.5,38 c-.8,34.8 h4,36.2 v10,27.5',
    'K': 'c3,8.8 c8.3,8.8 c8.3,20.5 c19.8,8.8 c24.8,8.6 c12.3,21 c26.2,38.6 c19.8,38.6 c8.3,24.5 c8.3,38.6 c3,38.6',
    'V': 'c3.3,9 c9,8.6 c18.8,31.8 c25.8,9 c30,8.6 c20.3,38.5 c15.5,38.5',
    'W': 'c3.2,9 c7.8,8.6 c14.5,30.8 c20.3,9 c25,9 c31.3,30.8 c36.5,9 c41,8.6 c33.2,39 c29.2,39 c21.7,15.5 c15.8,39 c11.8,39',
    '-': 'c3.5,25.6 c15.8,25.6 c15.8,29.5 c3.5,29.5',
    '/': 'c14.5,8.8 c18.5,8.8 c7,38.6 c3,38.6',
    '1': 'c3.2,15 c14,8.8 c18,8.8 c18,38.6 c11,38.6 c11,14.5 c4.6,18',
    '2': 'c3.7,15.5 h14,8 v25,16.5 c12.6,33.5 c25,33 c24.6,38.8 c3.3,38.8 c3.3,35.5 v18,17 h13.4,11.3 c6.4,17.8'}
FROM = {'Q': [(48, 4, 'ITEMS ACQUIRED'), (48, 7, '1P WEAPONS ACQUIRED'), (80, 0, 'ITEMS ACQUIRED')], 'B': [(43, 7, 'BODYGUARDS'), (79, 1, 'BLACKSMITH'), (48, 11, 'BODYGUARDS')], 'J': [(41, 7, 'SCREEN ADJUST')],
        'K': [(46, 3, 'RANKING'), (76, 4, 'RANKING'), (79, 1, 'BLACKSMITH')], 'V': [(41, 9, 'MOVIES'), (77, 17, 'INVENTORY'), (51, 1, 'SAVE FILE')],
        'W': [(80, 2, 'REWARD'), (43, 8, 'POWER-UP')], '-': [(43, 8, 'POWER-UP')], '/': [(41, 8, 'SAVE / LOAD')],
        '1': [(47, 3, '1P CHARACTER SELECT'), (48, 5, '1P POINTS ACQUIRED')], '2': [(47, 4, '2P CHARACTER SELECT'), (48, 6, '2P POINTS ACQUIRED')]}
found = {}                                     # outlines being worked out


@functools.lru_cache(1)
def curves():
    own = L.outlines(L.fitted()['shapes'])
    kept = {}
    if os.path.exists(STORE):
        d = json.load(open(STORE))
        kept = {c: p for c, p in d['shapes'].items() if d['nodes'].get(c) == MORE.get(c)}
    for c, nodes in MORE.items():
        g = glyph(c)
        own[c] = g.curves(np.array(found.get(c, kept.get(c, g.start))))
    own['q'] = [c * [1, .9] + [0, .1 * 7.9] for c in own['Q']]      # a lower Q: its tail has to end with its row
    own['s'] = [c * .74 + [.8, 38.9 * .26] for c in own['S']]       # K.O.s
    own['.'] = [L.straight([(3, 34.2), (7.6, 34.2), (7.6, 38.6), (3, 38.6)])]
    return own


def glyph(c):
    L.NODES[c] = MORE[c]             # read by L.Glyph; L.fitted() has been asked before
    try:
        return L.Glyph(c)
    finally:
        del L.NODES[c]


@functools.lru_cache(4096)
def polygon(ch, weight, fine=12):
    return bolder(curves()[ch], weight, fine)


def bolder(shape, weight, fine=12):
    """The outline as points, made bolder by `weight` (outline units) all around."""
    out = []
    for c in shape:
        a = (L.basis(fine) @ c).reshape(-1, 2)
        a = a[np.hypot(*(a - np.roll(a, 1, 0)).T) > 1e-3]
        d = np.roll(a, -1, 0) - a
        d /= np.maximum(np.hypot(*d.T), 1e-9)[:, None]
        n = np.stack([d[:, 1], -d[:, 0]], 1)           # to the right of the way
        p = np.roll(n, 1, 0)
        m = n + p
        m /= np.maximum((m * n).sum(1), .35)[:, None] * 1.  # mitred, but no spikes
        area = .5 * (a[:, 0] * np.roll(a[:, 1], -1) - np.roll(a[:, 0], -1) * a[:, 1]).sum()
        out.append((a, m, area))
    big = max(abs(q[2]) for q in out)
    side = np.sign(next(q[2] for q in out if abs(q[2]) == big))
    # The first loop is the outside; loops that run the same way would be holes only by the even-odd rule: they shrink.
    res = []
    for a, m, area in out:
        hole = abs(area) < big and inside(a[0], next(q[0] for q in out if abs(q[2]) == big))
        res.append(a + m * weight * np.sign(area) * (-1 if hole else 1))
    return res


def inside(p, poly):
    q = np.roll(poly, -1, 0)
    hit = (poly[:, 1] <= p[1]) != (q[:, 1] <= p[1])
    x = poly[hit, 0] + (p[1] - poly[hit, 1]) * (q[hit, 0] - poly[hit, 0]) / (q[hit, 1] - poly[hit, 1])
    return (x > p[0]).sum() % 2 == 1


def cover(polys, w, h, x, sx, y, sy, sub):
    """How much of each pixel lies inside: exact across, in sub rows a pixel."""
    rows, edge = (np.arange(h * sub) + .5) / sub, np.arange(w + 1)
    sums = np.zeros((h * sub, w))
    for c in polys:
        a = c * [sx, sy] + [x, y]
        b = np.roll(a, -1, 0)
        up = (a[:, 1] <= rows[:, None]) & (b[:, 1] > rows[:, None])
        down = (b[:, 1] <= rows[:, None]) & (a[:, 1] > rows[:, None])
        j, i = np.nonzero(up | down)
        at = a[i, 0] + (rows[j] - a[i, 1]) * (b[i, 0] - a[i, 0]) / (b[i, 1] - a[i, 1])
        np.add.at(sums, j, np.clip(edge[None, 1:] - at[:, None], 0, 1) * np.where(down[j, i], 1., -1.)[:, None])
    return np.minimum(np.abs(sums), 1).reshape(h, sub, w).mean(1)


@functools.lru_cache(512)
def extent(ch):
    x = np.concatenate([p[:, 0] for p in polygon(ch, 0.)])
    return x.min(), x.max()


def draw(word, size, frame, k=1, sub=6):
    """word: (letter, x of its left end, factor across) ...; frame: top of the capitals, their height, weight; all in pixels of the disc."""
    top, high, weight = frame
    sy = high / (FOOT - TOP)
    h, w = round(size[0] * k), round(size[1] * k)
    s = np.zeros((h, w))
    for ch, x, f in word:
        a, b = extent(ch)
        x0, x1 = x * k, (x + (b - a) * f) * k
        left, right = max(0, int(x0) - 2 - int(k)), min(w, int(x1) + 3 + int(k))
        if right > left:
            s[:, left:right] += cover(polygon(ch, weight), right - left, h, x0 - a * f * k - left, f * k, (top - TOP * sy) * k, sy * k, sub)
    return np.minimum(s, 1)


# ---- a row of the disc ------------------------------------------------------------------
def luma(rgb):
    return rgb @ np.array([.3, .59, .11])


def ink(cell, kind):
    """How much of each pixel is letter. kind: dark letters on a light glow, light ones on a dark shadow, or plain (no surroundings)."""
    a, l = cell[..., 3] / 255, luma(cell[..., :3])
    if kind == 'plain':
        return np.clip(a / max(np.percentile(a[a > .02], 97), .2), 0, 1)
    solid = a > .97
    if kind == 'light':
        top = np.percentile(l[solid], 98)
        return np.clip(a * l / top, 0, 1)
    prof = np.full(len(l), np.nan)
    for y in range(len(l)):
        if solid[y].sum() > 3:
            prof[y] = np.percentile(l[y][solid[y]], 12)
    near = l[(a > .5) & (a < .8)]
    light = np.percentile(near, 85) if len(near) > 20 else np.percentile(l[solid], 90)
    with np.errstate(invalid='ignore'):
        ok = prof < (np.nanmin(prof) + light) / 2           # the other rows have no letters
    prof = np.interp(np.arange(len(l)), np.nonzero(ok)[0], prof[ok])[:, None]
    s = np.clip(a * (light - l) / np.maximum(light - prof, 20), 0, 1)
    return s * np.clip((a - .42) / .2, 0, 1)


def words_in(b, text):
    """Where the words stand: split at the widest gaps."""
    x = np.nonzero(np.diff(np.pad(b.max(0) > .4, 1).astype(int)))[0]
    o = list(zip(x[::2].tolist(), x[1::2].tolist()))
    parts = text.split(' ')
    gaps = sorted(sorted(range(1, len(o)), key=lambda i: o[i][0] - o[i - 1][1])[len(o) - len(parts):]) if len(parts) > 1 else []
    cut = [0] + gaps + [len(o)]
    return [(t, o[i][0], o[j - 1][1]) for t, i, j in zip(parts, cut, cut[1:])]


def rooms(c):
    left = 2.6 if c in 'BDEFHIKLMNPRU' else 1.8 if c in 'CGOQS&' else .5
    right = 2.6 if c in 'HIMNU' else 1.8 if c in 'BDOQS&' else .4
    return left, right


def first(b, text):
    word = []
    for t, x0, x1 in words_in(b, text):
        pen, at = -rooms(t[0])[0], []
        for c in t:
            l, r = rooms(c)
            at.append(pen + l)
            pen += l + extent(c)[1] - extent(c)[0] + r
        f = (x1 - x0) / (pen - rooms(t[-1])[1])
        word += [(c, x0 + a * f, f) for c, a in zip(t, at)]
    return word


def solve(b, word, frame, blur, tie=12.):
    """Places, one width (a little free for each letter), frame."""
    chars, m = [w[0] for w in word], len(word)
    want = gaussian_filter(b, blur) if blur else b
    n = 2 * m
    p = np.r_[[w[1] for w in word], [w[2] for w in word], frame]
    usual = np.median(p[m:n])

    def make(p):
        return [(c, p[i], p[m + i]) for i, c in enumerate(chars)], tuple(p[n:])

    def shape(a):
        return gaussian_filter(a, blur) if blur else a

    def rest(p):
        f = p[m:n]
        return np.r_[(f / np.median(f) - 1) * tie, p[n + 2] * .02]

    def alone(p):
        w, fr = make(p)
        return [draw([q], b.shape, fr, 1, 5) for q in w]

    def miss(p):
        return np.r_[(shape(np.minimum(sum(alone(p)), 1)) - want).ravel(), rest(p)]

    def slope(p):
        w, fr = make(p)
        one = alone(p)
        s, r = sum(one), rest(p)
        base = np.minimum(s, 1)
        J = np.zeros((s.size + len(r), len(p)))
        for j in range(n):
            q, h = p.copy(), 2e-3 if j < m else 2e-3 * usual
            q[j] += h
            i = j % m
            J[:s.size, j] = shape((np.minimum(s + draw([make(q)[0][i]], b.shape, fr, 1, 5) - one[i], 1) - base) / h).ravel()
            J[s.size:, j] = (rest(q) - r) / h
        for j in range(n, n + 3):
            q, h = p.copy(), 1e-2
            q[j] += h
            J[:, j] = (miss(q) - np.r_[(shape(base) - want).ravel(), r]) / h
        return J
    low = np.full(len(p), -np.inf)
    low[m:n] = usual * .4                                   # never mirrored
    p = np.maximum(p, low + 1e-3)
    r = least_squares(miss, p, jac=slope, bounds=(low, np.inf), x_scale=np.r_[np.ones(m), np.full(m, usual * .1), 1, 1, 1], loss='soft_l1', f_scale=.15,
                      max_nfev=12 if blur else 25)
    return make(r.x)


def fit(b, text, weight=0.):
    """-> (letters as for draw, frame, how far off)"""
    full = np.minimum(b, 1).sum(1)
    y = np.nonzero((b.max(1) > .5) & (full > .12 * full.max() if 'Q' in text.upper() else True))[0]    # the tail of a Q reaches further down
    frame = y[0] + .3, y[-1] + .4 - y[0], weight
    word = first(b, text)
    for blur in (2.5, 1., 0):
        word, frame = solve(b, word, frame, blur, 40. if blur > 2 else 12.)
    return word, frame, float(np.sqrt(((draw(word, b.shape, frame) - b) ** 2).mean()))


# ---- outlines the main menu does not have ------------------------------------------------
def learn(ch):
    """Fits one letter to its copies in the big titles, everything around it as it stands."""
    from disc_art import us
    g, n = glyph(ch), 0
    got = [(ink(np.asarray(us(e, k)).astype(float), 'dark'), t) for e, k, t in FROM[ch]]
    p = g.start
    for turn in range(3):
        jobs, start = [], []
        for b, text in got:
            word, frame, _ = fit(b, text, .5)
            for i, (c, x, f) in enumerate(word):
                if c == ch:
                    a, e = extent(c)
                    u, v = max(0, int(x) - 3), min(b.shape[1], int(x + (e - a) * f) + 4)
                    others = draw([q for j, q in enumerate(word) if j != i], b.shape, frame)
                    jobs.append((b[:, u:v], others[:, u:v], u, frame))
                    start += [x - a * f, f]
        n = len(p)
        sy = [j[3][1] / (FOOT - TOP) for j in jobs]

        def miss(q):
            out = []
            for k, (b, o, u, (top, high, weight)) in enumerate(jobs):
                x, f = q[n + 2 * k:n + 2 * k + 2]
                s = cover(bolder(g.curves(q[:n]), weight), b.shape[1], b.shape[0], x - u, f, top - TOP * sy[k], sy[k], 6)
                out.append((np.minimum(s + o, 1) - b).ravel())
            f = q[n + 1::2]
            return np.concatenate(out + [(q[:n] - g.start) * g.pull * .5, (f - np.array(start[1::2])) * 6])
        r = least_squares(miss, np.r_[p, start], loss='soft_l1', f_scale=.08, max_nfev=20, diff_step=2e-3,
                          x_scale=np.r_[np.ones(n), np.tile([1, .05], len(jobs))])
        p = r.x[:n]
        found[ch] = p.tolist()
        for f in (curves, polygon, extent):
            f.cache_clear()
    return ch, found[ch], [fit(b, t, .5)[2] for b, t in got]


def learned():
    if os.path.exists(STORE) and json.load(open(STORE))['nodes'] == MORE:
        return
    L.fitted()
    with ProcessPoolExecutor(3) as ex:
        got = list(ex.map(learn, sorted(FROM, key=lambda c: -len(MORE[c]))))
    for c, _, m in got:
        print(c, ' '.join('%.3f' % q for q in m), flush=True)
    json.dump({'nodes': MORE, 'shapes': {c: p for c, p, _ in got}}, open(STORE, 'w'))
    for f in (curves, polygon, extent):
        f.cache_clear()



# ---- what stands on the disc -------------------------------------------------------------
# (entry, part): kind, height of a row (0: the picture is one title), words ('' : not in this type, left as it is).
SHEETS = {}


def sheet(e, first, kind, step, *texts):
    for i, t in enumerate(texts):
        if t:
            SHEETS[e, first + i] = kind, step, t if step else [t]


sheet(41, 3, 'dark', 0, 'OPTIONS', 'SETTINGS', 'CONTROLS', 'SOUND', 'SCREEN ADJUST', 'SAVE / LOAD', 'MOVIES', 'OPENING')
sheet(42, 5, 'dark', 0, 'ENCYCLOPEDIA', 'THE THREE KINGDOMS', 'OFFICERS')
sheet(43, 4, 'dark', 0, 'CAMP', 'OFFICERS', 'ITEMS', 'BODYGUARDS', 'POWER-UP')
sheet(44, 3, 'dark', 0, 'SELECT CHARACTER')
sheet(45, 5, 'dark', 0, 'SELECT SCENARIO')
sheet(46, 2, 'dark', 0, 'SELECT COURSE', 'RANKING', 'TIME ATTACK', 'BRIDGE MELEE', 'SUDDEN DEATH', 'RAMPAGE', 'SPEED STRIKE', 'GATEKEEPER')
sheet(47, 3, 'dark', 0, '1P CHARACTER SELECT', '2P CHARACTER SELECT')
sheet(48, 3, 'dark', 0, 'RATING', 'ITEMS ACQUIRED', '1P POINTS ACQUIRED', '2P POINTS ACQUIRED', '1P WEAPONS ACQUIRED', '2P WEAPONS ACQUIRED',
      '1P BODYGUARD RATING', '2P BODYGUARD RATING', 'BODYGUARDS', 'SAVE', 'POWER-UP ITEMS ACQUIRED')
sheet(51, 1, 'dark', 0, 'SAVE FILE', 'LOAD FILE')
sheet(52, 0, 'dark', 0, 'RESULTS', 'RANKING')
sheet(64, 7, 'dark', 0, 'SELECT SCENARIO', 'SELECT CHARACTER')
sheet(76, 3, 'dark', 0, 'XTREME MODE', 'RANKING', 'TUTORIAL')
sheet(77, 14, 'dark', 0, 'PREPARATION', 'DESTINATION', 'SWITCH OFFICERS', 'INVENTORY')
sheet(78, 35, 'dark', 0, 'SHOP')
sheet(79, 1, 'dark', 0, 'BLACKSMITH')
sheet(80, 0, 'dark', 0, 'ITEMS ACQUIRED', 'OFFICERS OBTAINED', 'REWARD')
sheet(81, 1, 'dark', 0, 'POWER-UP ITEMS ACQUIRED', 'FINAL RESULTS', 'RANKING')

sheet(41, 12, 'light', 24, ['SETTINGS', 'CONTROLS', 'SOUND', 'SCREEN ADJUST', 'SAVE / LOAD', 'MOVIES', 'OPENING', '', 'EVENTS', 'DEFAULT',
      '1P CONTROLS', '2P CONTROLS', 'VIBRATION', 'BOW CONTROL', 'SETUP', 'SYSTEM', 'BGM VOLUME', 'SE VOLUME', 'SOUND TEST', 'SAVE', 'LOAD', 'EVENTS',
      'ENDING - WEI', 'ENDING - WU', 'ENDING - SHU', 'ENDING - OTHER', 'OTHER', 'OPENING EDIT', 'VARIATIONS', 'REPEAT', 'PLAY', 'MAP EVENT'],
      ['ON', 'OFF', 'REVERSE', 'NORMAL', 'STEREO', 'MONO', 'MANUAL', 'AUTO', 'OFF'])
sheet(42, 8, 'light', 24, ['THE THREE KINGDOMS', 'OFFICERS'])
sheet(43, 10, 'light', 24, ['OFFICERS', 'ITEMS', 'BODYGUARDS', 'POWER-UP'])
sheet(46, 10, 'light', 48, ['TIME ATTACK', 'BRIDGE MELEE', 'SUDDEN DEATH', 'RAMPAGE', 'SPEED STRIKE', 'GATEKEEPER'])
sheet(76, 6, 'light', 24, ['NEW GAME', 'RESUME', 'RANKING', 'TUTORIAL'])
sheet(77, 18, 'light', 24, ['DESTINATION', 'INVENTORY', 'SWITCH OFFICERS', 'INTERIM SAVE', 'EXIT', 'qUIT 2P'])
sheet(78, 36, 'light', 24, ['BUY', 'EXIT'])
sheet(79, 2, 'light', 24, ['UPGRADE', 'EXIT'])
sheet(44, 8, 'plain', 20, ['K.O.s', 'POINTS', 'TIME'])
sheet(45, 12, 'plain', 20, ['K.O.s', 'POINTS', 'TIME'])
sheet(48, 16, 'plain', 24, ['ACQUIRED', 'DISCARDED'])
sheet(48, 19, 'plain', 24, ['K.O.s', 'OFFICERS DEFEATED', 'TIME', 'BONUS', 'TOTAL POINTS', 'REWARDS', 'SURVIVAL BONUS', 'EXPERIENCE'])
sheet(51, 3, 'plain', 24, ['TIME', 'DIFFICULTY'])
sheet(64, 10, 'plain', 20, ['K.O.s', 'POINTS', 'TIME'])
sheet(48, 17, 'dark', 24, ['NEW', 'DUPLICATE'])
sheet(80, 3, 'dark', 24, ['NEW', 'DUPLICATE', 'A NEW RECRUIT', 'A PRISONER'])
for e, k in ((76, 11), (81, 6)):
    sheet(e, k, 'plain', 20, ['MISSIONS', 'BONUS IRON', 'TITLE'])
for e, k in ((76, 8), (77, 20), (78, 39)):
    sheet(e, k, 'plain', 20, ['HEALTH', 'RESERVES', 'BONUS IRON', 'PURCHASES', 'ITEM', 'SELECT 2P', 'ALLIED OFFICERS'])
sheet(80, 4, 'plain', 20, ['POINTS', 'RATE', 'REWARD', 'PRISONER RANSOM', 'TOTAL REWARD', 'FUNDS'])


# Edit and Destiny Mode: the numbers of their files on the PC; modes/hd_modes.py brings the pictures (extra()).
sheet(0x880, 3, 'dark', 0, 'EDIT MODE', 'OFFICER BIO', 'INPUT NAME', 'SELECT GENDER', 'SELECT FACE', 'SELECT BODY STYLE', 'SELECT CLOTHING',
      'SELECT MOTION', 'SELECT VOICE')
sheet(0x880, 12, 'light', 24, ['NAME', 'GENDER', 'FACE', 'BODY', 'CLOTHING', 'MOTION', 'VOICE', 'FINISH'])
sheet(0x880, 13, 'plain', 20, ['NAME', 'MOTION', 'VOICE'])
sheet(0x881, 3, 'dark', 0, 'DESTINY MODE', 'CREATE CHARACTER', 'TUTORIAL')
sheet(0x881, 6, 'dark', 24, ['NAME', 'GENDER', 'FACE', 'BODY', 'VOICE', 'WEAPON', 'OFFICER', 'CONFIRM'])
sheet(0x881, 8, 'light', 24, ['NEW GAME', 'RESUME', 'TUTORIAL'])
sheet(0x882, 1, 'dark', 0, 'BRIEFING')
sheet(0x883, 1, 'dark', 0, 'HOME', 'OBTAIN SKILL', 'APPEARANCE', 'SAVE')
sheet(0x883, 5, 'light', 24, ['OBTAIN SKILL', 'APPEARANCE', 'SAVE', 'DEPART'])
sheet(0x883, 6, 'plain', 24, ['SKILL POINTS', 'TOTAL SKILL POINTS', 'RANK', 'PREREQUISITE'])
sheet(0x884, 0, 'dark', 0, 'SKILL POINTS OBTAINED', 'EVALUATION', 'RATING', 'WEAPONS OBTAINED')
sheet(0x884, 4, 'plain', 24, ['OBJECTIVES', 'VICTORY', 'SKILL POINTS OBTAINED', 'TOTAL SKILL POINTS', 'MILITARY RATING', 'K.O.s', 'OFFICERS DEFEATED',
      'BASE CAPTAINS DEFEATED', 'STRATEGY RATING', 'TACTICAL K.O.s', '', 'LETTERS OBTAINED', 'CONTRIBUTION TO UNIT'])
sheet(0x885, 1, 'dark', 0, 'STRATEGY')
sheet(0x888, 1, 'dark', 0, 'FINAL RESULTS', 'REGISTER EDIT CHARACTER')
sheet(0x888, 3, 'dark', 24, ['SELECT REGISTRY FILE', 'SELECT WEAPON', 'SAVE'])
sheet(0x888, 5, 'plain', 24, ['TOTAL K.O.s', 'TOTAL TACTICAL K.O.s', 'TOTAL LETTERS OBTAINED', 'TOTAL SKILL POINTS', 'FINAL RANK'])
EXTRA = {}


def extra(pictures):
    """{(entry, part): [picture in each of its palettes]}"""
    EXTRA.update({k: v for k, v in pictures.items() if k in SHEETS})
    rows.cache_clear()
    known.cache_clear()


def pictures(key):
    """A sheet in its palettes; [] if it has not been brought."""
    from disc_art import us
    return EXTRA.get(key, []) if key[0] >= 0x800 else [us(*key, pal) for pal in ((0, 1) if key == (41, 13) else (0,))]


# Words on the shared sheets: (entry, palettes) -> kind, {rectangle: words}. The palettes as disc_art.region() finds them.
MENU = ['PREPARATION', 'CONDITIONS', 'PERSONAL', 'UNIT INFO', 'OVERVIEW', 'BATTLE LOG', '2P EXIT', 'INTERIM SAVE', 'OBJECTIVES', 'OBJECTIVES']
THREE = ['WEAPON', 'ITEMS', 'BODYGUARDS'] * 2


def column(x, y, w, h, texts):
    return {(x, y + i * h, x + w, y + i * h + h): t for i, t in enumerate(texts) if t}


STATUS = [['LIFE', 'LEVEL', 'POINTS'], ['MUSOU', 'RATING', 'EXPERIENCE'], ['ATTACK', 'MORALE', 'POWER'], ['DEFENSE', 'TROOPS', 'ATTACKS'],
          ['MODEL', '', 'WEIGHT'], ['RANK', 'COMMANDER', 'OFFICERS']]
LEVELS, ANSWERS = column(192, 0, 64, 24, ['NOVICE', 'EASY', 'NORMAL', 'HARD', 'CHAOS']), column(188, 120, 60, 24, ['YES', 'NO'])
CELLS = [
    (23, (0,), 'dark', column(0, 0, 128, 32, MENU)),
    (23, (1,), 'dark', column(128, 0, 128, 24, THREE)),
    (23, (2,), 'plain', column(128, 144, 128, 24, ['WEAPON', 'INVENTORY', 'ITEMS', 'INVENTORY', 'BODYGUARD', 'BODYGUARDS'])),
    (23, (4,), 'light', {**column(0, 320, 96, 24, MENU + ['START', 'RESUME']), **column(96, 440, 128, 24, THREE)}),
    (23, (17,), 'plain', column(96, 320, 88, 20, ['OBJECTIVE', 'TIME LIMIT', 'SKILL POINTS'])),
    (23, (5,), 'plain', column(96, 392, 96, 24, ['VICTORY', 'DEFEAT'])),
    (23, (6,), 'plain', {(184, 344, 214, 368): 'VS', (184, 368, 248, 392): 'COMMANDER', (96, 584, 240, 608): 'SAVES REMAINING'}),
    (24, (0,), 'dark', {(0, 0, 128, 32): 'PAUSE'}),
    (24, (1,), 'light', column(0, 32, 128, 24, ['RESUME', 'RETRY', 'CHARACTER', 'EXIT', 'PASSWORD', 'RANKING'])),
    (24, (2,), 'plain', column(0, 176, 104, 24, ['TIME', 'K.O.s', 'CURRENT', 'BEST', 'POINTS'])),
    (0, (35, 72), 'dark', LEVELS),
    (0, (8, 35), 'dark', ANSWERS),
    (0, (70,), 'plain', {**{(x, y * 20, x2, y * 20 + 20): t for y, line in enumerate(STATUS)
                            for t, (x, x2) in zip(line, ((257, 320), (320, 384), (384, 488))) if t}, (352, 312, 440, 336): 'DIFFICULTY'}),
    (0, (63,), 'plain', column(472, 120, 40, 20, ['LIFE', 'MUSOU', 'ATK', 'DEF', 'SPD', 'BOW', 'HORSE', 'LUCK', 'FILL', 'CHARGE'])),
    (0, (61,), 'plain', {(44, 128, 166, 150): 'TIME LEFT'})]


# ---- colours -----------------------------------------------------------------------------
def spread(top, weight, sigma):
    """Carried on softly from where the weight is into where there is none."""
    out, have = np.zeros_like(top), np.zeros(weight.shape)
    for s in (sigma, sigma * 2, sigma * 4, sigma * 10):
        k = gaussian_filter(weight, s, truncate=5)
        c = np.stack([gaussian_filter(top[..., i] * weight, s, truncate=5) for i in range(top.shape[2])], 2)
        new = np.clip(1 - have, 0, 1) * np.clip(k * 12, 0, 1)
        out += c / np.maximum(k, 1e-6)[..., None] * new[..., None]
        have += new
    return out


def apart(cell, s, frame, kind):
    """The picture (with alpha) taken apart -> colour and alpha of the letters for every row, what lies behind them (premultiplied)."""
    p = cell / 255.
    p = np.dstack([p[..., :3] * p[..., 3:], p[..., 3]])
    rows, sure = np.arange(len(p)), s > (.97 if (s > .97).sum() > 40 else .85)
    w = sure.sum(1) * ((rows >= frame[0] + .6) & (rows + 1 <= frame[0] + frame[1] - .6))      # the outer rows are mixed with the light
    have = w >= 2
    c = np.array([np.median(p[y][sure[y]], 0) if have[y] else np.zeros(4) for y in rows])
    if kind in ('dark', 'plain'):                           # changes evenly from top to bottom
        k = np.exp(-.5 * ((rows[:, None] - rows[None]) / 3) ** 2) * (have * np.minimum(w, 30))[None]
        out = np.zeros_like(c)
        for y in rows:
            X = np.stack([np.ones(len(rows)), rows - y], 1) * np.sqrt(k[y] / max(k[y].max(), 1e-30))[:, None]
            out[y] = np.linalg.lstsq(X, c * np.sqrt(k[y] / max(k[y].max(), 1e-30))[:, None], rcond=None)[0][0]
        inner = np.nonzero(have)[0]
        out[:inner[0]], out[inner[-1] + 1:] = out[inner[0]], out[inner[-1]]
        c = out
    else:
        c = np.repeat(np.average(c[have], 0, w[have])[None], len(c), 0)
    c = c.clip(0, 1)
    if kind == 'plain':
        return c, np.zeros_like(p)
    b = (p - s[..., None] * c[:, None]) / np.maximum(1 - s, .3)[..., None]
    trust = np.clip(1 - s / .55, 0, 1) ** 2
    pure = trust[..., None] > .98
    b = np.where(pure, p, b).clip(0, 1)
    soft = spread(b, np.maximum(trust, 1e-4 * (s < .7)), .7)
    if kind == 'dark':                                      # one light behind all: its colour hardly changes, the disc has blotches of it
        tone = spread(np.dstack([b[..., :3], b[..., 3]]), trust * (b[..., 3] > .3), 5.)
        tone = tone[..., :3] / np.maximum(tone[..., 3:], 1e-3)
        a = np.where(pure, b[..., 3:], soft[..., 3:])
        a = np.stack([gaussian_filter(a[..., 0], .4)], 2)
        return c, np.dstack([tone * a, a]).clip(0, 1)
    return c, np.where(pure, b, soft).clip(0, 1)


SMOOTH = {'dark': .75, 'light': .45, 'plain': 0.}


def painted(cell, kind, word, frame, k, sub=8):
    """The row again, k times as large."""
    h, w = cell.shape[:2]
    H, W = round(h * k[1]), round(w * k[0])
    c, b = apart(cell, draw(word, (h, w), frame), frame, kind)
    s = np.minimum(large(word, (h, w), frame, k, sub), 1)[..., None]
    if k[0] > 1.5:                                          # the edge of a glow is a flight of steps on the disc
        b = np.stack([gaussian_filter(b[..., i], SMOOTH[kind], mode='nearest') for i in range(4)], 2)
    b = np.stack([np.asarray(Image.fromarray(b[..., i].astype(np.float32)).resize((W, H), Image.BICUBIC)) for i in range(4)], 2).clip(0, 1)
    at = (np.arange(H) + .5) / k[1] - .5
    c = np.stack([np.interp(at, np.arange(h), c[:, i]) for i in range(4)], 1)[:, None]
    o = s * c + (1 - s) * b
    under = b[..., :3].sum((0, 1)) / max(b[..., 3].sum(), 1e-6) if b[..., 3].max() > .02 else c[..., :3] / np.maximum(c[..., 3:], 1e-3)
    return straight(o, under)


def straight(o, under):
    """Premultiplied -> 0 to 255 with alpha; what is not seen gets the colour of what lies around, or edges turn dark when filtered."""
    a, e = o[..., 3:], 4e-3
    return np.dstack([((o[..., :3] + e * under) / (a + e)).clip(0, 1), a]) * 255


def large(word, size, frame, k, sub=8):
    top, high, weight = frame
    sy = high / (FOOT - TOP)
    h, w = round(size[0] * k[1]), round(size[1] * k[0])
    s = np.zeros((h, w))
    for ch, x, f in word:
        a, b = extent(ch)
        left, right = max(0, int(x * k[0] - 2 - k[0])), min(w, int((x + (b - a) * f) * k[0] + 3 + k[0]))
        if right > left:
            s[:, left:right] += cover(polygon(ch, weight, 48), right - left, h, (x - a * f) * k[0] - left, f * k[0], (top - TOP * sy) * k[1],
                                      sy * k[1], sub)
    return s


def jobs():
    """Every row to redraw: (name, cell, kind, words)"""
    from disc_art import us
    out = []
    for key, (kind, step, texts) in SHEETS.items():
        if not pictures(key):
            continue
        a = np.asarray(pictures(key)[0]).astype(float)
        out += [('%d,%d,%d' % (*key, i), a[i * step:(i + 1) * step] if step else a, kind, t) for i, t in enumerate(texts) if t]
    for e, pals, kind, cells in CELLS:
        for p in pals:
            a = us(e, None, p)
            out += [('%d,p%d,%d,%d' % (e, p, *box[:2]), np.asarray(a.crop(box)).astype(float), kind, t) for box, t in cells.items()]
    return out


def set_row(job):
    name, cell, kind, text = job
    try:
        word, frame, off = fit(ink(cell, kind), text, .3)
    except (IndexError, ValueError, np.linalg.LinAlgError):  # not found: such a row stays as it is
        return name, {'text': text, 'word': [], 'frame': [0, 0, 0], 'off': 9.}
    return name, {'text': text, 'word': [[c, round(float(x), 4), round(float(f), 5)] for c, x, f in word],
                  'frame': [round(float(q), 4) for q in frame], 'off': round(off, 4)}


STORE_ROWS = STORE.replace('relabel', 'relabel_rows')


@functools.lru_cache(1)
def rows():
    """The fits, worked out once and kept beside the outlines."""
    learned()
    shapes = json.load(open(STORE))['shapes']
    todo, kept = jobs(), {}
    away = {'%d,%d,' % k for k in SHEETS if not pictures(k)}
    if os.path.exists(STORE_ROWS):
        d = json.load(open(STORE_ROWS))
        if d['shapes'] == shapes:
            kept = d['rows']
    kept = {**{n: q for n, q in kept.items() if n[:n.rfind(',') + 1] in away},
            **{j[0]: kept[j[0]] for j in todo if kept.get(j[0], {}).get('text') == j[3]}}
    todo = [j for j in todo if j[0] not in kept or kept[j[0]]['off'] > .16]
    if todo:
        with ProcessPoolExecutor(3) as ex:
            kept.update(ex.map(set_row, sorted(todo, key=lambda j: -len(j[3])), chunksize=4))
        new = STORE_ROWS + '.%d.new' % os.getpid()
        json.dump({'shapes': shapes, 'rows': kept}, open(new, 'w'))
        os.replace(new, STORE_ROWS)
    return kept


# ---- for hd_labels.py --------------------------------------------------------------------
def good(r):
    return r is not None and r['off'] < .16


def rgba(a):
    return Image.fromarray(a.clip(0, 255).round().astype(np.uint8), 'RGBA')


@functools.lru_cache(1)
def known():
    """What a picture of the disc is, found by its pixels: also with only its left part (disc_art.whole(crop=))."""
    out = {}
    for key in SHEETS:
        for im in pictures(key):
            for q in (im, im.crop((0, 0, 112, im.height))):
                out[q.size, q.tobytes()] = key
    return out


def redrawn(im, big, factor):
    """big: the upscaled picture im; the rows that are known are set again in it."""
    key = known().get((im.size, im.tobytes()))
    if not key:
        return big
    kind, step, texts = SHEETS[key]
    a, out = np.asarray(im).astype(float), big.copy()
    for i, t in enumerate(texts):
        r = rows().get('%d,%d,%d' % (*key, i))
        if good(r):
            cell = a[i * step:(i + 1) * step] if step else a
            out.paste(rgba(painted(cell, kind, r['word'], r['frame'], factor)), (0, round(i * step * factor[1])))
    return out


def cell(e, pal, box, factor):
    """A word of a shared sheet by its rectangle, or None."""
    from disc_art import us
    r = rows().get('%d,p%d,%d,%d' % (e, pal, *box[:2]))
    if not good(r):
        return None
    kind = next(k for x, pals, k, cells in CELLS if x == e and pal in pals and tuple(box) in cells)
    return rgba(painted(np.asarray(us(e, None, pal).crop(box)).astype(float), kind, r['word'], r['frame'], factor))


@functools.lru_cache(1)
def bearings():
    """Air left and right of every letter, the gap between words: from all words that are not squeezed. In outline units."""
    chars = sorted(curves())
    at = {c: i for i, c in enumerate(chars)}
    A, y = [], []
    n = len(chars)
    for r in filter(good, rows().values()):
        top, high, weight = r['frame']
        f = np.median([q[2] for q in r['word']])
        if f * (FOOT - TOP) / high < .9:
            continue
        ends, w = [], iter(r['word'])
        for t in r['text'].split(' '):
            ends += [(next(w), j == len(t) - 1) for j in range(len(t))]
        for (p, last), (q, _) in zip(ends, ends[1:]):
            line = np.zeros(2 * n + 1)
            line[at[p[0]]] = line[n + at[q[0]]] = 1
            line[-1] = last
            a, b = extent(p[0])
            A.append(line)
            y.append((q[1] - p[1] - (b - a) * p[2]) / f)
    A = np.vstack([A, np.eye(2 * n + 1)[:-1] * .3])         # rare letters stay near the usual
    usual = np.array([rooms(c)[1] for c in chars] + [rooms(c)[0] for c in chars])
    x = np.linalg.lstsq(A, np.r_[y, usual * .3], rcond=None)[0]
    return {c: (x[n + i], x[i]) for c, i in at.items()}, x[-1]


def new_row(im, text, factor, left=None, right=None, center=False):
    """A row the disc does not have, in the way of the others on its sheet. left, right: in its pixels."""
    key = known().get((im.size, im.tobytes()))
    air, space = bearings()
    if not key or not set(text) <= set(MORE) | set(L.NODES) | {' '}:
        return None
    kind, step, texts = SHEETS[key]
    a = np.asarray(im).astype(float)
    near = [(a[i * step:(i + 1) * step], r) for i, t in enumerate(texts) if t and good(r := rows()['%d,%d,%d' % (*key, i)])]
    return new_word(near, kind, (step, im.width), text, factor, left, right, center)


def new_cell(e, pal, boxes, text, width, left, right, factor):
    """A word a shared sheet does not have, in the way of the ones in these rectangles."""
    from disc_art import us
    kind = next(k for x, pals, k, cells in CELLS if x == e and pal in pals and tuple(boxes[0]) in cells)
    sheet = us(e, None, pal)
    near = [(np.asarray(sheet.crop(b)).astype(float), rows()['%d,p%d,%d,%d' % (e, pal, *b[:2])]) for b in boxes]
    return new_word(near, kind, (near[0][0].shape[0], width), text, factor, left, right)


def new_word(near, kind, size, text, factor, left=None, right=None, center=False):
    air, space = bearings()
    step, width = size
    top, high, weight = np.median([r['frame'] for _, r in near], 0)
    f = high / (FOOT - TOP)
    f *= min(1.02, np.percentile([np.median([q[2] for q in r['word']]) / f for _, r in near], 60))
    start = np.median([r['word'][0][1] for _, r in near])
    word, x = [], 0.
    for i, c in enumerate(text):
        if c == ' ':
            x += space
            continue
        x += air[c][0] if word else 0
        word.append([c, x])
        x += extent(c)[1] - extent(c)[0] + air[c][1]
    long = x - air[text[-1]][1]
    left = start if left is None else left
    right = width - 3 if right is None else right
    f = min(f, (right - left) / long)
    x0 = (left + right - long * f) / 2 if center else left
    word = [[c, x0 + q * f, f] for c, q in word]
    # Its surroundings: how the ones of the other rows follow from their letters.
    seen = []
    for a, r in near[:6]:
        s = draw(r['word'], a.shape[:2], r['frame'])
        seen.append((s, *apart(a, s, r['frame'], kind)))
    g = shadow(tuple(round(float(v), 3) for v in np.median([halo(s, b) for s, c, b in seen], 0)) if kind != 'plain' else (1, 0, 1, 0))
    c = np.median([c for s, c, b in seen], 0)
    k = np.concatenate([b[(b[..., 3] > .5) & (s < .05)] for s, _, b in seen]) if kind != 'plain' else np.ones((1, 4))
    tone = np.median(k[:, :3] / k[:, 3:], 0) if len(k) else np.zeros(3)
    s = np.minimum(large(word, (step, width), (top, high, weight), factor), 1)
    b = np.clip(g(s, factor[0]), 0, 1)
    b = (gaussian_filter(b, SMOOTH[kind] * factor[0]) if SMOOTH[kind] else b)[..., None]
    at = (np.arange(len(s)) + .5) / factor[1] - .5
    c = np.stack([np.interp(at, np.arange(step), c[:, i]) for i in range(4)], 1)[:, None]
    s = s[..., None]
    o = s * c + (1 - s) * np.dstack([tone * b, b])
    return rgba(straight(o, tone if kind != 'plain' else c[..., :3] / np.maximum(c[..., 3:], 1e-3)))


def halo(s, b):
    f = lambda g: (np.clip(shadow(g)(s, 1), 0, 1) - b[..., 3])[s < .3]
    return least_squares(f, [.8, 1.5, 2., .5], bounds=([.3, 0, .3, 0], [6, 9, 9, 9])).x


def shadow(g):
    return lambda s, k: gaussian_filter(s, g[0] * k) * g[1] + gaussian_filter(s, g[2] * k) * g[3]


if __name__ == '__main__':
    began = time.time()
    for name, d in sorted(rows().items(), key=lambda q: -q[1]['off'])[:25]:
        print('%.3f %-14s %s' % (d['off'], name, d['text']))
    print(len(rows()), 'rows, %.0f s' % (time.time() - began))
