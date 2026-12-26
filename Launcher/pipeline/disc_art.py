"""The words in the menu pictures, taken from the player's own US disc (Dynasty Warriors 5 Xtreme Legends).
Its pictures have the parts and the layout of the PC ones at 2/3 of the size, so most are simply enlarged.
Where the PC game shows less of a picture than the US game did, the art is stored narrower (narrow=...) and the
DLL draws it wider again: Overhaul/src/game/wide_labels.cpp has the same numbers. Rows the US game does not
have are painted in a similar letter."""
import functools
import title
from dw5fmt import *
from textures import *

K = 1  # hd_labels.py makes the same pictures this many times larger ...
LARGE = None  # ... from an upscaled US picture: function(picture, factor) in place of enlarge
REDRAWN = None  # ... and with the words set again from outlines: relabel.py
ART = {}  # (PC entry, package, index): function(old picture) -> new picture


# ---- reading the disc ------------------------------------------------------------
@functools.lru_cache(8)
def us_entry(e):
    """An entry of the US archive and the pictures of each of its parts: {part: [offset]}; also {None: all}."""
    b = unpack(xl_archive().read(e))
    n = u32(b, 0)[0]
    parts, at, p = [], {None: []}, 0
    if 0 < n < 600:
        o = align(4 + 4 * n, 16)
        for s in u32(b, 4, n):
            parts.append((o, o + 16 * s))
            o += 16 * s
    while (p := b.find(b'TIM2\x04\x00', p)) >= 0:
        at[None].append(p)
        for i, (x, y) in enumerate(parts):
            if x <= p < y:
                at.setdefault(i, []).append(p)
        p += 16
    return b, at


@functools.lru_cache(128)
def us(e, part, pal=0, n=0):
    b, at = us_entry(e)
    return tim2(b[at[part][n]:], pal)


# ---- putting it into the PC pictures -----------------------------------------------
def grown(im, factor=1.5):
    f = factor if isinstance(factor, tuple) else (factor, factor)
    return enlarge(im, factor) if K == 1 else LARGE(im, (f[0] * K, f[1] * K))


def blank(im):
    return Image.new('RGBA', im.size, (0, 0, 0, 0))


def narrower(im, width):
    """Squeezed to a width, colours weighted by how much of them is seen."""
    return enlarge(im, (width / im.width, 1)) if im.width > width else im


def whole(key, e, part, pal=0, narrow=None, factor=1.5, crop=None, n=0):
    def paint(im):
        art = us(e, part, pal, n)
        if crop:
            art = art.crop((0, 0, crop, art.height))
        art = grown(art, factor)
        if narrow:
            art = narrower(art, narrow * K)
        assert art.width <= im.width and art.height <= im.height + 2 * K, (key, art.size, im.size)
        out = blank(im)
        out.paste(art, (0, 0))
        return out
    ART[key] = paint


def rows(key, e, part, which, style, step=24, pal=0, narrow=None, factor=1.5, em=35, align='left', x=8, maxw=None):
    """which: for every row of the PC picture the row of the US one, or the words to paint."""
    def paint(im):
        art = grown(us(e, part, pal), factor)
        h = round(step * factor) * K
        if narrow:
            art = narrower(art, narrow * K)
        out = blank(im)
        mids = []
        for i, r in enumerate(which):
            if isinstance(r, int):
                cell = art.crop((0, r * h, min(art.width, im.width), r * h + h))
                out.paste(cell, (0, i * h))
                ys = np.nonzero((np.asarray(cell)[:, :, 3] > 128).any(1))[0]
                if len(ys):
                    mids.append((ys[0] + ys[-1] + 1) / 2)
        mid = float(np.median(mids))
        wide = min(art.width, im.width)
        for i, r in enumerate(which):
            if isinstance(r, str):
                new = REDRAWN and not narrow and REDRAWN.new_row(us(e, part, pal), r, (factor * K, factor * K), None if align == 'left' else x / factor,
                                                                None if align == 'left' else us(e, part, pal).width - x / factor, align == 'center')
                if new:
                    out.paste(new, (0, i * h))
                    continue
                y = i * h + mid
                box = (x * K, y - h / 2, wide - x * K, y + h / 2)
                lab = label(im.size, r, style, box, None, align, em * K, maxw * K if maxw else wide - 2 * x * K, k=K)
                a = np.asarray(lab).copy()  # the game cuts the rows out of the sheet
                a[:i * h], a[i * h + h:] = 0, 0
                out = merge(out, Image.fromarray(a, 'RGBA'))
        return out
    ART[key] = paint


def look(im):
    """What a word looks like, to tell palettes apart: how much of it there is, its dark and its light side."""
    p = np.asarray(im).reshape(-1, 4).astype(np.float32)
    s = p[p[:, 3] > 128]
    if len(s) < 12:
        return None
    s = s[np.argsort(s[:, :3].sum(1), kind='stable'), :3]
    k = max(1, len(s) // 4)
    return np.concatenate([s[:k].mean(0), s[-k:].mean(0), s.mean(0)])


@functools.lru_cache(None)
def seen(e, part, pal, box):
    return look(us(e, part, pal).crop(box))


CHOSEN = {}  # palettes found for region()


def cut(e, part, pal, box, alone=False):
    """A rectangle (in US pixels) of a US picture, enlarged. alone: without a trace of the words next to it."""
    if K == 1:
        return enlarge(us(e, part, pal).crop(box))
    word = REDRAWN and part is None and REDRAWN.cell(e, pal, box, (1.5 * K, 1.5 * K))
    if word:
        x, y, x1, y1 = [round(v * 1.5) * K for v in box]
        out = Image.new('RGBA', (x1 - x, y1 - y), (0, 0, 0, 0))
        out.paste(word, (round(box[0] * 1.5 * K) - x, round(box[1] * 1.5 * K) - y))
        return out
    im = us(e, part, pal)  # with a little of what is around it, for the upscaler
    if alone:
        cell = np.pad(np.asarray(im.crop(box)), ((8, 8), (8, 8), (0, 0)), 'edge')
        art = grown(Image.fromarray(cell, 'RGBA'))
        return art.crop([12 * K, 12 * K, art.width - 12 * K, art.height - 12 * K])
    x, y = max(0, box[0] - 8) & ~1, max(0, box[1] - 8) & ~1
    art = grown(im.crop((x, y, min(im.width, box[2] + 8), min(im.height, box[3] + 8))))
    return art.crop([round(v * 1.5) * K - o * 3 * K // 2 for v, o in zip(box, (x, y, x, y))])


def faded(art, left, right, width=None, glow=True):
    """On the disc the glow around many words is chopped off where their rectangle ends: carried on for so many
    pixels to either side, softer and softer. The word becomes that much narrower. glow: False for words without one, which only get the room."""
    size = width or art.width, art.height
    a = np.asarray(narrower(art, size[0] - left - right)).astype(np.float32)
    out = np.zeros((size[1], size[0], 4), np.float32)
    out[:, left:size[0] - right] = a
    kernel = np.exp(-0.5 * (np.arange(-3 * K, 3 * K + 1) / (1.2 * K)) ** 2)
    for n, edge, at in () if not glow else ((left, a[:, 0], lambda i: left - 1 - i), (right, a[:, -1], lambda i: size[0] - right + i)):
        seen = np.convolve(edge[:, 3], kernel / kernel.sum(), 'same')
        for i in range(n):
            t = (i + 1) / (n + 1)
            out[:, at(i), :3] = edge[:, :3]
            out[:, at(i), 3] = (edge[:, 3] * (1 - t) + seen * t) * (0.5 + 0.5 * np.cos(np.pi * t))
    return Image.fromarray(np.clip(out + .5, 0, 255).astype(np.uint8), 'RGBA')


def lowered(art, n):
    """n pixels further down, with the end of the glow above it: some words begin where their rectangle does."""
    if not n:
        return art
    a = np.asarray(art).astype(np.float32)
    out = np.concatenate([np.repeat(a[:1], n, 0), a[:-n]])
    out[:n, :, 3] *= (0.5 - 0.5 * np.cos(np.pi * np.arange(1, n + 1) / (n + 1)))[:, None]
    return Image.fromarray(np.clip(out + .5, 0, 255).astype(np.uint8), 'RGBA')


def region(out, old, e, box, shift=(0, 0), part=None, pals=range(16), pal=None, air=None):
    """Copies a rectangle (in US pixels) to its place, in the US palette that looks most like the PC picture.
    air: room for the glow (left, right, above), in pixels of the PC picture; above None: only room, no glow."""
    to = [round(v * 1.5) for v in box]
    to = [v * K for v in (to[0] + shift[0], to[1] + shift[1], to[2] + shift[0], to[3] + shift[1])]
    known = e, part, box, shift
    if pal is None and K > 1:
        pal = CHOSEN[known]  # the picture has been made in the usual size before
    if pal is None:
        want, best = look(old.crop(to)), None
        for k in pals:
            have = seen(e, part, k, box)
            if have is not None:
                d = float(np.abs(have - want).sum())
                if best is None or d < best[0]:
                    best = d, k
        pal = CHOSEN[known] = best[1]
    art = cut(e, part, pal, box, bool(air))
    if air:
        art = lowered(faded(art, air[0] * K, air[1] * K, glow=air[2] is not None), (air[2] or 0) * K)
    out.paste(art, to[:2])
    return pal


# ---- 1: main menu --------------------------------------------------------------------
# The game shows the whole width (648 and 432).
MAIN = list(range(7)) + ['EMPIRES'] + list(range(8, 12)) + ['QUIT GAME']  # row 7, LOAD ORIGINAL, is never shown (letters.INSTEAD)
ART[1, 2, 0] = title.small
rows((1, 5, 0), 40, 5, MAIN, 'big_caps', step=48, factor=2.25, em=79, x=22)
rows((1, 6, 0), 40, 6, MAIN, 'glow_caps', step=48, em=53, x=13)

# --- 2: options --------------------------------------------------------------------
for k in range(3, 11):
    whole((2, k, 0), 41, k)
rows((2, 12, 0), 41, 12, [
    0, 1, 2, 3, 4, 5, 6, 9, 'RETURN', 8, 31, 'SUBTITLES', 'VOICE', 'CHARACTERS', 'FOG DENSITY', 10, 11, 12, 13, 14,
    'ACTION', 'MAIN', 'SUB', 16, 17, 18, 'GRAPHICS', 'FRAME SKIP', 'ANTI-ALIAS', 'FILTERING',
    'SHADOWS', 'RESOLUTION', 'FULL SCREEN', 'BRIGHTNESS', 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30,
    'ADVANCED', 'BLOOM', 'CUSTOM', 'SHADER'], 'white_caps')
for i, style in enumerate(('yellow_caps', 'grey_caps')):
    rows((2, 13, i), 41, 13, [0, 1, 3, 2, 4, 5, 'JAPANESE', 'ENGLISH', 'HIGH', 'MIDDLE', 'LOW', 'CUSTOM', 0, 1, 'SEMI-AUTO',
                              7, 6, 'MANY', 3, 'FEW'], style, pal=i, align='center', em=30, x=3)
for k in (14, 21, 23, 28):
    whole((2, k, 0), 41, k)

# --- 3: encyclopedia ----------------------------------------------------------------
for k in (3, 4, 5, 6, 8):
    whole((3, k, 0), 42, k + 2, narrow=252)
whole((3, 7, 0), 42, 9)


def index_kingdoms(part):
    """The first four signs of the officer index; the others are Chinese phonetic signs."""
    def paint(im):
        art = grown(us(42, part)).crop((0, 0, 48 * K, 192 * K))
        out = clear(im, (0, 0, im.width, 192 * K))
        out.paste(art, (0, 0))
        return out
    return paint


ART[3, 9, 0], ART[3, 10, 0] = index_kingdoms(11), index_kingdoms(12)

# --- 4 to 11, 15: camp, character select, results, save files, legend mode -------------
for k in range(4, 9):
    whole((4, k, 0), 43, k)
rows((4, 11, 0), 43, 10, [0, 1, 2, 3], 'white_caps')
for (e, k), (other, part) in {
        (4, 12): (43, 11), (4, 13): (43, 12), (4, 17): (43, 15),
        (5, 2): (44, 3), (5, 3): (44, 4), (5, 4): (44, 5), (5, 7): (44, 8),
        (6, 4): (45, 5), (6, 11): (45, 12),
        (7, 1): (46, 2), (7, 2): (46, 3), (7, 3): (46, 4), (7, 4): (46, 5), (7, 5): (46, 6), (7, 6): (46, 7), (7, 7): (46, 8),
        (7, 8): (46, 9),
        (8, 3): (47, 3), (8, 4): (47, 4), (8, 5): (47, 5), (8, 6): (47, 6), (8, 8): (47, 8),
        (9, 14): (48, 17), (9, 15): (48, 18), (9, 16): (48, 19), (9, 20): (48, 23), (9, 21): (48, 24), (9, 22): (48, 25),
        (10, 1): (51, 1), (10, 2): (51, 2), (10, 3): (51, 3), (10, 4): (51, 4), (10, 6): (51, 6),
        (11, 0): (52, 0), (11, 1): (52, 1), (11, 3): (52, 3),
        (15, 6): (64, 7), (15, 7): (64, 8), (15, 9): (64, 10), (15, 10): (64, 11), (15, 11): (64, 12), (15, 12): (64, 13),
        (15, 14): (64, 15)}.items():
    whole((e, k, 0), other, part)
for k in range(11):
    whole((9, k, 0), 48, k + 3)
whole((9, 13, 0), 48, 16, narrow=126)
for k in (9, 10):
    whole((7, k, 0), 46, k + 1, narrow=252)
for i in range(48):  # the officers' names
    whole((4, 18 + i, 0), 43, 16 + i)
    whole((5, 8 + i, 0), 44, 9 + i)
    whole((8, 10 + i, 0), 47, 10 + i)
    whole((10, 7 + i, 0), 51, 7 + i)
    whole((15, 63 + i, 0), 64, 65 + i)
for i in range(34):  # battles
    whole((10, 55 + i, 0), 51, 55 + i)

# --- 17 to 22: xtreme mode ------------------------------------------------------------
for e, other, ks in ((17, 76, (3, 4, 5, 6, 7, 8, 11, 12)), (18, 77, (14, 15, 16, 17, 18, 19, 20, 24, 25)), (19, 78, (35, 39)),
                     (20, 79, (1,)), (21, 80, range(6)), (22, 81, (1, 2, 3, 6, 7, 8))):
    for k in ks:
        whole((e, k, 0), other, k)
for e, k, other in ((17, 10, 76), (18, 26, 77)):
    for i in (0, 1):
        whole((e, k, i), other, k, pal=i)
for e, k, other in ((19, 36, 78), (20, 2, 79)):
    whole((e, k, 0), other, k, crop=112, narrow=126)
for e, k, other in ((17, 13, 76), (17, 14, 76), (22, 4, 81), (22, 5, 81)):
    whole((e, k, 0), other, k, narrow=60)
for e, k, other in ((17, 9, 76), (18, 21, 77)):
    whole((e, k, 0), other, k, narrow=144)

# --- battle titles, results of a battle, scenarios ---------------------------------------
for k in range(148):
    whole((2157, k, 0), 32, None, n=k)
for k in range(1, 36, 2):
    whole((2168, k, 0), 63, None, n=k)


def verdict(k):
    def paint(im):
        a = np.asarray(grown(us(37, None, n=k))).astype(np.float32)
        out = np.asarray(im).copy()
        if k % 2:
            out[:96 * K, :384 * K] = a + .5
        else:  # the halo is kept as brightness, not as alpha
            out[:96 * K, :384 * K, :3] = a[:, :, :3] * a[:, :, 3:] / 255 + .5
        return Image.fromarray(out, 'RGBA')
    return paint


for k in range(242):
    ART[2160, k, 0] = verdict(k)


# --- the shared sheets -------------------------------------------------------------------
SHARED = [(192, y, 256, y + 24) for y in range(0, 120, 24)] + [(188, 120, 248, 144), (188, 144, 248, 168)] + \
         [(x, y, x2, y + 20) for y in range(0, 120, 20) for x, x2 in ((257, 320), (320, 384), (384, 488))] + \
         [(432, y, 472, y + 24) for y in range(120, 312, 24)] + [(472, y, 512, y + 20) for y in range(120, 320, 20)] + \
         [(352, 312, 440, 336), (44, 128, 166, 150), (420, 480, 477, 496)]


def shared(im, log=None):
    """2089: difficulty, yes/no, status words, bodyguard skills."""
    out = im
    for box in SHARED:
        to = [round(v * 1.5) * K for v in box]
        out = clear(out, to)
        pal = region(out, im, 0, box, part=None, pals=range(96))
        if log is not None:
            log.append((box, pal))
    # RANK: only as wide as the DLL leaves room for, before the number (labels.cpp)
    place = [v * K for v in (384, 150, 480, 180)]
    word = out.crop(place)
    out = clear(out, place)
    out.paste(narrower(word, 72 * K), place[:2])
    return out


for i in (0, 1):
    ART[2089, 0, i] = shared

LEFT = [(0, y, 128, y + 32) for y in range(0, 320, 32)]
SMALL = [(0, y, 96, y + 24) for y in range(320, 608, 24)]
RIGHT = [(128, y, 256, y + 24) for y in range(0, 288, 24)]
LOWER = [(96, y, 224, y + 24) for y in range(440, 584, 24)]
# These have a palette of their own; next to each other those are hard to tell apart.
OTHER = {(96, 320, 184, 340): 17, (96, 340, 184, 360): 17, (184, 320, 256, 344): 11, (184, 344, 214, 368): 6, (184, 368, 248, 392): 6,
         (96, 360, 184, 380): 17, (96, 392, 192, 416): 5, (96, 416, 192, 440): 5, (224, 460, 256, 480): 15, (96, 584, 240, 608): 6}


# Room for the glow; words of one list stand below each other and begin at the same place.
AIR = {**{b: (0, 4, 0) for b in LEFT}, **{b: (4, 5, 0) for b in SMALL}, **{b: (4, 5, 2) for b in LOWER}, (96, 584, 240, 608): (4, 4, None), (184, 368, 248, 392): (2, 2, None),
       **{(96, y, 184, y + 20): (3, 3, None) for y in (320, 340, 360)}}
# MAIN MENU is not on the disc: put together from the letters of RESUME, WEAPON and ITEMS (cell, from, to, rows down).
RESUME, WEAPON, ITEMS = (0, 584, 96, 608), (96, 440, 224, 464), (96, 464, 224, 488)
M, E, U = (RESUME, 61, 80, 0), (RESUME, 18, 32, 0), (RESUME, 45, 61, 0)
A, N, I = (WEAPON, 36, 53, 1), (WEAPON, 87, 103, 1), (ITEMS, 1, 6, 1)


def composed(words, e, part, pal, width, air, space=4):
    """Words from letters of the disc, together `width` wide. air as for region(), space: half the gap between words."""
    f, lines = 1.5 * K, []
    for word in words:
        cells = [(lowered(cut(e, part, pal, cell, True), round(down * f)), round(x0 * f), round(x1 * f)) for cell, x0, x1, down in word]
        line, x = Image.new('RGBA', (sum(c[2] - c[1] for c in cells), cells[0][0].height), (0, 0, 0, 0)), 0
        for art, x0, x1 in cells:
            line.paste(art.crop((x0, 0, x1, art.height)), (x, 0))
            x += x1 - x0
        lines.append(line)
    left, right, space = air[0] * K, air[1] * K, space * K
    room = width - left - right - 2 * space * (len(words) - 1)
    out, x = Image.new('RGBA', (width, lines[0].height), (0, 0, 0, 0)), 0
    for i, line in enumerate(lines):
        l, r = left if i == 0 else space, right if i == len(lines) - 1 else space
        w = room * line.width // sum(o.width for o in lines) + l + r
        out.paste(faded(line, l, r, w), (x, 0))
        x += w
    return out


def battle_menu(im, log=None):
    """2148: preparation and pause menu."""
    out = clear(im, [v * K for v in (321, 516, 384, 552)])
    # remains of older words, MAIN MENU; the edge of the picture above "pts."
    for box in (144, 570, 276, 588), (0, 912, 384, 948), (336, 720, 384, 724):
        out = clear(out, [v * K for v in box])
    for box in LEFT + SMALL + RIGHT + LOWER + list(OTHER):
        out = clear(out, [round(v * 1.5) * K for v in box])
        pal = region(out, im, 23, box, pals=range(32), pal=OTHER.get(box), air=AIR.get(box))
        if log is not None:
            log.append((box, pal))
    pal = CHOSEN[23, None, RESUME, (0, 0)]
    if REDRAWN:
        k = 1.5 * K
        main = REDRAWN.new_cell(23, pal, [RESUME, WEAPON, ITEMS], 'MAIN MENU', 96, (4 + AIR[RESUME][0]) / 1.5, (140 - AIR[RESUME][1]) / 1.5, (k, k))
    else:
        main = composed(((M, A, I, N), (M, E, N, U)), 23, None, pal, 140 * K, AIR[RESUME])
    out.paste(main.crop((0, 0, 140 * K, main.height)), (3 * K if not REDRAWN else 0, 912 * K))
    return out


PAUSE = [(0, 0, 128, 32)] + [(0, y, 128, y + 24) for y in range(32, 176, 24)] + [(0, y, 104, y + 24) for y in range(176, 296, 24)]


def challenge_menu(im, log=None):
    """2149: challenge mode pause menu. There is a row of digits above it on PC."""
    out = im
    for box in PAUSE:
        to = [round(v * 1.5) for v in box]
        out = clear(out, [v * K for v in (to[0], to[1] + 36, to[2], to[3] + 36)])
        pal = region(out, im, 24, box, shift=(0, 36), pals=range(32))
        if log is not None:
            log.append((box, pal))
    return out


ART[2148, 0, 0] = battle_menu
ART[2149, 0, 0] = challenge_menu
