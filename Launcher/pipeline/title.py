"""The title: the logo of the player's own Dynasty Warriors 5 disc with "Ultimate Definitive Edition" below it, in the brushed silver
the PC game has for its word "Special".
The picture takes the whole sheet of the PC game's logo (512x1024) and is shown WIDE x HIGH units large at LEFT, TOP: title.cpp in the
DLL has the same numbers (the game's own logo is 219x304 at 146, 18, cut out of 390x540).
  title.py OUT.png   a look at it on the ground colour of the game"""
import functools
import os
import sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont
import dw5fmt as f
from textures import enlarge, tim2

LEFT, TOP, WIDE, HIGH = 16, 56, 480, 276     # units of the 512x448 screen
LOGO = (9, 0, 462, 201.6)                    # in the picture, in units: x, y, width, height (the disc draws it 440x192)
WORDS, BASE = 'Ultimate Definitive Edition', 241   # its line
SHAPE = 1.25 / (480 / 448)                   # a unit is that much wider than high on a 4:3 picture
DISC = os.environ['DW5_US_ISO']
S = 9                                        # pixels a unit is high while the words are made


@functools.lru_cache(1)
def disc_logo():
    """The logo as the disc has it: 440x192."""
    if not os.path.exists(DISC):
        raise RuntimeError('The title needs the US disc of Dynasty Warriors 5 (the first game): ' + DISC)
    fs = f.iso_files(DISC)
    if 'SLUS_211.53' not in fs:
        raise RuntimeError('Not the US Dynasty Warriors 5 disc: ' + DISC)
    with open(DISC, 'rb') as h:
        h.seek(fs['LINKDATA.IDX'][0] * f.SECTOR)
        idx = h.read(fs['LINKDATA.IDX'][1])
    b = f.unpack(f.Archive(idx, DISC, fs['LINKDATA.BIN'][0] * f.SECTOR).read(34))
    im = tim2(b[b.find(b'TIM2\x04\x00', b.find(b'TIM2\x04\x00') + 16):], 0).convert('RGBA')
    assert im.size == (440, 192), im.size
    return im


def grow(mask, r):
    """A mask larger by r pixels all around, with round corners."""
    if r <= 0:
        return mask
    a = np.asarray(mask).astype(np.float32) / 255
    out = a.copy()
    n = int(r + 1)
    for dy in range(-n, n + 1):          # a disc, row by row: the widest run of the row, then the largest over the rows
        w = r * r - dy * dy
        if w < 0:
            continue
        half = int(round(w ** .5))
        row = np.asarray(Image.fromarray((a * 255).astype(np.uint8)))
        cum = running(row, half)
        moved = np.zeros_like(cum)
        if dy >= 0:
            moved[dy:] = cum[:cum.shape[0] - dy]
        else:
            moved[:dy] = cum[-dy:]
        out = np.maximum(out, moved / 255)
    return Image.fromarray((out * 255 + .5).astype(np.uint8))


def running(a, half):
    """The largest value within `half` pixels to either side."""
    out, reach = a, 0
    while reach < half:
        step = min(half - reach, max(1, reach))
        left, right = np.zeros_like(out), np.zeros_like(out)
        left[:, :-step], right[:, step:] = out[:, step:], out[:, :-step]
        out = np.maximum(out, np.maximum(left, right))
        reach += step
    return out


@functools.lru_cache(1)
def words():
    """The line in square pixels, S to a unit of height, as wide as the picture; (picture, y of its top in units)."""
    w, h = round(WIDE * SHAPE * S), round(62 * S)
    size = 60 * S
    font = ImageFont.truetype('georgiab.ttf', size)
    gaps = [.012 + .03 * (WORDS[i:i + 2] == 'fi') for i in range(len(WORDS))]      # the f and the dot of the i would touch
    length = sum(font.getlength(c) for c in WORDS) + sum(gaps[:-1]) * size
    size = round(size * (WIDE - 34) * SHAPE * S / length)
    font = ImageFont.truetype('georgiab.ttf', size)
    length = sum(font.getlength(c) for c in WORDS) + sum(gaps[:-1]) * size
    line = Image.new('L', (w, h), 0)
    d, x, base = ImageDraw.Draw(line), (w - length) / 2, h * .70
    for c, gap in zip(WORDS, gaps):
        d.text((x, base), c, font=font, fill=255, anchor='ls')
        x += font.getlength(c) + gap * size
    cap = font.getbbox('E', anchor='ls')[1] * -1
    e = cap / 100
    masks = [line] + [grow(line, r * e) for r in (2.6, 4.6, 10.5, 15.5)]
    # Brushed: rows of slightly different light, each drawn out over a stretch of the line.
    rnd = np.random.default_rng(5)
    streak = rnd.normal(0, 1, (h // 3 + 1, w // 160 + 2)).astype(np.float32)
    streak = np.asarray(Image.fromarray(streak).resize((w, h), Image.BICUBIC))
    y = np.clip((np.arange(h) - (base - cap)) / cap, -.3, 1.3)[:, None]
    light = 236 - 62 * np.clip(y, 0, 1) ** 1.3 + 9 * np.exp(-((y - .42) / .1) ** 2)
    silver = np.clip(light + streak * 5, 0, 255)
    fill = np.stack([silver, silver * .992, silver * .985], 2)
    rim = np.clip(150 - 95 * y, 40, 190) * np.ones((1, w), np.float32)
    rim = np.stack([rim, rim * .99, rim * .98], 2)
    a = [np.asarray(m).astype(np.float32)[..., None] / 255 for m in masks]
    out = np.zeros((h, w, 3), np.float32)
    out = rim * a[4]
    for m, colour in ((a[3], 6), (a[2], 178), (a[1], 14)):
        out = out * (1 - m) + colour * m
    out = out * (1 - a[0]) + fill * a[0]
    soft = Image.new('L', (w, h), 0)
    soft.paste(masks[4], (round(3.5 * e), round(4.5 * e)))
    soft = np.asarray(soft.filter(ImageFilter.GaussianBlur(4 * e))).astype(np.float32)[..., None] / 255 * .8
    alpha = a[4] + soft * (1 - a[4])
    im = np.concatenate([out / np.maximum(alpha, 1e-3), alpha * 255], 2)
    return Image.fromarray(np.clip(im + .5, 0, 255).astype(np.uint8), 'RGBA'), BASE - base / S


def over(under, art, box):
    """art laid into the box (in pixels, may have fractions) of a picture."""
    x, y, w, h = box
    a = np.asarray(art).astype(np.float32)
    a = np.concatenate([a[..., :3] * a[..., 3:] / 255, a[..., 3:]], 2)
    size = under.size
    inv = (art.width / w, 0, -x * art.width / w, 0, art.height / h, -y * art.height / h)
    shrink = max(1, art.width / w), max(1, art.height / h)
    planes = []
    for i in range(4):
        p = Image.fromarray(a[..., i])
        if max(shrink) > 1.01:           # first to the size it gets, then into its place
            small = max(1, round(art.width / shrink[0])), max(1, round(art.height / shrink[1]))
            p = p.resize(small, Image.LANCZOS)
            m = (p.width / w, 0, -x * p.width / w, 0, p.height / h, -y * p.height / h)
        else:
            m = inv
        planes.append(np.asarray(p.transform(size, Image.AFFINE, m, Image.BICUBIC)))
    b = np.clip(np.stack(planes, 2), 0, 255)
    b[..., :3] = np.minimum(b[..., :3], b[..., 3:])
    u = np.asarray(under).astype(np.float32)
    ua, ba = u[..., 3:] / 255, b[..., 3:] / 255
    alpha = ba + ua * (1 - ba)
    colour = (b[..., :3] + u[..., :3] * ua * (1 - ba)) / np.maximum(alpha, 1e-4)
    return Image.fromarray(np.clip(np.concatenate([colour, alpha * 255], 2) + .5, 0, 255).astype(np.uint8), 'RGBA')


def small(im):
    """For the archive of the game: the recipe of disc_art.py."""
    return picture(im.width, im.height, enlarge(disc_logo(), 2))


def picture(w, h, logo):
    """The whole in w x h pixels; logo: the disc's, in any size."""
    px, py = w / WIDE, h / HIGH
    im = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    line, top = words()
    im = over(im, line, (0, top * py, w, line.height / S * py))
    im = over(im, logo, (LOGO[0] * px, LOGO[1] * py, LOGO[2] * px, LOGO[3] * py))
    a = np.asarray(im).copy()            # nothing at the edge that would be drawn out by the filter
    a[:2, :, 3] = a[-2:, :, 3] = 0
    a[:, :1, 3] = a[:, -1:, 3] = 0
    return Image.fromarray(a, 'RGBA')


if __name__ == '__main__':
    import hd_labels as hd
    logo = hd.large(disc_logo(), (4, 4)) if '-hd' in sys.argv else enlarge(disc_logo(), 2)
    p = picture(1200, 644, logo)
    g = Image.new('RGBA', (1280, 960), (84, 72, 58, 255))
    g.alpha_composite(p, (round(LEFT * 2.5), round(TOP * 2.1429)))
    g.convert('RGB').save(sys.argv[1])
