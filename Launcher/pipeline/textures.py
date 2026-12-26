"""Reads, decodes, repaints and re-encodes the game's GT1G textures.
Only the 4x4 blocks that changed are re-encoded; the rest stay byte for byte."""
import struct
import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont



def distance(mask, reach):
    """Distance of every True pixel to the nearest False one, exact up to reach."""
    far = float(reach + 1)
    g = np.where(mask, far, 0).astype(np.float32)
    for sign in (1, -1):  # along columns
        a = g if sign == 1 else g[::-1]
        for i in range(1, a.shape[0]):
            np.minimum(a[i], a[i - 1] + 1, out=a[i])
    g2, out = g * g, (g * g).copy()
    for d in range(1, min(reach, g.shape[1] - 1) + 1):  # along rows
        np.minimum(out[:, d:], g2[:, :-d] + d * d, out=out[:, d:])
        np.minimum(out[:, :-d], g2[:, d:] + d * d, out=out[:, :-d])
    return np.minimum(np.sqrt(out), far)


def blurred(a, radius):
    im = Image.fromarray((np.clip(a, 0, 1) * 255 + .5).astype(np.uint8), 'L')
    return np.asarray(im.filter(ImageFilter.GaussianBlur(radius))).astype(np.float32) / 255


FONTS = {'serif': 'palab.ttf', 'plain': 'segoeuib.ttf', 'sans': 'segoeui.ttf', 'serif_i': 'palabi.ttf',
         'flare': 'Candara.ttf', 'arial': 'arial.ttf'}  # flare: the closest to the letters of the US menus


class Pack:
    """All textures of one unpacked archive entry, addressed by (package number, index)."""

    def __init__(self, data):
        self.data, self.at = bytearray(data), {}
        p = k = 0
        while (p := data.find(b'GT1G0300', p)) >= 0:
            size, table, n = struct.unpack_from('<3I', data, p + 8)
            offs = [struct.unpack_from('<I', data, p + table + 4 * i)[0] for i in range(n)] if n < 1000 else []
            for i, o in enumerate(offs):
                q = p + table + o
                end = p + (table + offs[i + 1] if i + 1 < n else size)
                self.at[k, i] = (q + 8, end, 1 << (data[q + 2] & 15), 1 << (data[q + 2] >> 4), data[q + 1])
            p += 8
            k += 1

    def image(self, key):
        o, end, w, h, f = self.at[key]
        if f == 8:
            return Image.frombytes('RGBA', (w, h), bytes(self.data[o:o + w * h]), 'bcn', 3)
        assert f == 6, (key, f)
        return Image.frombytes('RGBA', (w, h), bytes(self.data[o:o + w * h // 2]), 'bcn', 1)

    def store(self, key, new):
        """Writes the blocks of a DXT5 texture that differ from what is there."""
        o, end, w, h, f = self.at[key]
        size = 16 if f == 8 else 8  # DXT5 or opaque DXT1
        assert f in (6, 8) and new.size == (w, h) and end - o == w * h * size // 16, key
        old, new = np.asarray(self.image(key)), np.asarray(new)
        blocks = lambda a: a.reshape(h // 4, 4, w // 4, 4, 4).swapaxes(1, 2).reshape(-1, 16, 4)
        a, b = blocks(old), blocks(new)
        idx = np.nonzero((a != b).any(axis=(1, 2)))[0]
        if len(idx):
            enc = dxt5(b[idx])[:, 16 - size:]
            raw = np.frombuffer(self.data, np.uint8, end - o, o).reshape(-1, size).copy()
            raw[idx] = enc
            self.data[o:end] = raw.tobytes()
        return len(idx)


def dxt5(b):
    """n x 16 x 4 RGBA pixels -> n x 16 bytes."""
    n = len(b)
    out = np.zeros((n, 16), np.uint8)
    al = b[:, :, 3].astype(np.float32)
    a0, a1 = al.max(1), al.min(1)
    ramp = np.stack([a0, a1] + [((7 - i) * a0 + i * a1) / 7 for i in range(1, 7)], 1)
    code = np.abs(al[:, :, None] - ramp[:, None, :]).argmin(2).astype(np.uint64)
    code[a0 == a1] = 0
    bits = np.zeros(n, np.uint64)
    for i in range(16):
        bits |= code[:, i] << np.uint64(3 * i)
    out[:, 0], out[:, 1] = a0, a1
    for i in range(6):
        out[:, 2 + i] = (bits >> np.uint64(8 * i)) & np.uint64(255)
    # colour: ends of the main axis, ignoring what cannot be seen
    c = b[:, :, :3].astype(np.float32)
    wt = np.maximum(al, 1e-3)[:, :, None]
    mean = (c * wt).sum(1) / wt.sum(1)
    d = (c - mean[:, None]) * np.sqrt(wt)
    cov = np.einsum('nij,nik->njk', d, d)
    axis = np.linalg.eigh(cov)[1][:, :, 2]
    t = np.einsum('nij,nj->ni', c - mean[:, None], axis)
    seen = al > 8
    hi = np.where(seen, t, -1e9).max(1)
    lo = np.where(seen, t, 1e9).min(1)
    hi, lo = np.where(hi < -1e8, 0, hi), np.where(lo > 1e8, 0, lo)
    pack = lambda e: ((np.clip(e[:, 0], 0, 255) * 31 / 255 + .5).astype(np.uint32) << 11 |
                      (np.clip(e[:, 1], 0, 255) * 63 / 255 + .5).astype(np.uint32) << 5 |
                      (np.clip(e[:, 2], 0, 255) * 31 / 255 + .5).astype(np.uint32))
    p0, p1 = pack(mean + axis * hi[:, None]), pack(mean + axis * lo[:, None])
    p0, p1 = np.maximum(p0, p1), np.minimum(p0, p1)
    un = lambda p: np.stack([(p >> 11) * 255 / 31, (p >> 5 & 63) * 255 / 63, (p & 31) * 255 / 31], 1)
    e0, e1 = un(p0), un(p1)
    pal = np.stack([e0, e1, (2 * e0 + e1) / 3, (e0 + 2 * e1) / 3], 1)
    ci = ((c[:, :, None] - pal[:, None]) ** 2).sum(3).argmin(2).astype(np.uint32)
    ci[p0 == p1] = 0
    bits = np.zeros(n, np.uint32)
    for i in range(16):
        bits |= ci[:, i] << np.uint32(2 * i)
    out[:, 8:10] = p0.astype('<u2')[:, None].view(np.uint8)
    out[:, 10:12] = p1.astype('<u2')[:, None].view(np.uint8)
    out[:, 12:16] = bits.astype('<u4')[:, None].view(np.uint8)
    return out


# ---- pictures of the PlayStation 2 disc ------------------------------------------
def tim2(b, pal=0):
    """The first picture of a TIM2 file, in one of its palettes of 16 colours. There 128 is opaque."""
    assert b[:4] == b'TIM2', b[:4]
    _, clut, size, head, _, _, _, colour, kind, w, h = struct.unpack_from('<IIIHHBBBBHH', b, 16)
    assert kind in (4, 5), ('picture type', kind)
    p = 16 + head
    d = np.frombuffer(b, np.uint8, size, p)
    if kind == 4:
        d = np.stack([d & 15, d >> 4], 1).ravel()
    n = {1: 2, 2: 3, 3: 4}[colour & 63]
    assert n == 4, ('palette', colour)
    c = np.frombuffer(b, np.uint8, clut, p + size).reshape(-1, 4)
    if kind == 5 and not colour & 128:  # stored in blocks of 8 x 2
        c = c[:256].reshape(8, 4, 8, 4)[:, [0, 2, 1, 3]].reshape(256, 4)
    c = (c[16 * pal:16 * pal + 16] if kind == 4 else c).copy()
    c[:, 3] = np.minimum(c[:, 3].astype(int) * 255 // 128, 255)
    return Image.fromarray(c[d[:w * h]].reshape(h, w, 4), 'RGBA')


def enlarge(im, factor=1.5):
    """Larger by a factor (or one for each direction); colours of see-through pixels do not bleed in."""
    fx, fy = factor if isinstance(factor, tuple) else (factor, factor)
    size = round(im.width * fx), round(im.height * fy)
    a = np.asarray(im).astype(np.float32)
    al = a[:, :, 3:] / 255
    chans = [Image.fromarray(v, 'F').resize(size, Image.LANCZOS) for v in np.moveaxis(np.concatenate([a[:, :, :3] * al, al], 2), 2, 0)]
    r = np.stack([np.asarray(c) for c in chans], 2)
    al = np.clip(r[:, :, 3:], 0, 1)
    plain = np.asarray(im.convert('RGB').resize(size, Image.BILINEAR)).astype(np.float32)
    rgb = np.where(al > .02, r[:, :, :3] / np.maximum(al, .02), plain)
    out = (np.clip(np.concatenate([rgb, al * 255], 2), 0, 255) + .5).astype(np.uint8)
    # nothing to be seen in a whole block of the texture: nothing to store either
    h, w = out.shape[0] // 4 * 4, out.shape[1] // 4 * 4
    blocks = out[:h, :w].reshape(h // 4, 4, w // 4, 4, 4)
    blocks[(blocks[..., 3].max((1, 3)) < 5)[:, None, :, None].repeat(4, 1).repeat(4, 3)] = 0
    out[:h, :w] = blocks.reshape(h, w, 4)
    return Image.fromarray(out, 'RGBA')


# ---- label styles --------------------------------------------------------------
# fill: colour at the top and bottom of a capital. layers: (colour, grow, blur, strength)
# from the back to the front, in texture pixels. Colours were measured on the originals.
CREAM, INK, BROWN = (214, 205, 178), (28, 28, 24), (84, 52, 8)
STYLES = {
    'white': dict(font='serif', fill=((236, 236, 234), (231, 231, 231)), layers=[((41, 39, 33), 2.4, 0.9, 1.0)]),
    'yellow': dict(font='serif', fill=((241, 221, 70), (233, 205, 57)), layers=[((90, 52, 8), 1.8, 1.0, 1.0)]),
    'black_rim': dict(font='serif', fill=((240, 240, 239), (226, 226, 226)), layers=[((0, 0, 0), 2.0, 1.6, 1.0)]),
    'title': dict(font='serif', fill=(INK, BROWN), layers=[(CREAM, 3.2, 4.0, 0.75), (CREAM, 1.5, 0.8, 1.0)]),
    'rimmed': dict(font='serif', fill=(INK, BROWN), layers=[(CREAM, 2.0, 0.8, 1.0)]),
    'menu': dict(font='serif', fill=((255, 253, 250), (246, 240, 232)), layers=[((56, 28, 10), 2.4, 0.9, 1.0)]),
    'red': dict(font='serif', fill=((66, 16, 10), (104, 30, 12)), layers=[]),
    'dark': dict(font='serif', fill=((40, 26, 12), (60, 40, 16)), layers=[]),
    'big': dict(font='serif', fill=((255, 255, 255), (255, 255, 255)), layers=[((20, 24, 40), 3.0, 4.0, 0.7)]),
    'plain': dict(font='arial', fill=((28, 28, 24), (28, 28, 24)), layers=[]),
    'fire': dict(font='serif', fill=((206, 74, 20), (160, 36, 10)), layers=[((255, 246, 214), 2.6, 1.6, 1.0)]),
    'black_halo': dict(font='serif_i', fill=((0, 0, 0), (12, 10, 8)), layers=[((236, 230, 206), 2.6, 2.4, 0.95)]),
    'gold': dict(font='serif_i', fill=((112, 84, 44), (176, 146, 84)), layers=[((240, 226, 170), 2.2, 1.6, 0.95)]),
    'silver': dict(font='serif', fill=((226, 230, 236), (176, 184, 198)), layers=[((40, 48, 66), 2.0, 1.4, 1.0)]),
    'plate': dict(font='serif', fill=((244, 238, 224), (222, 210, 190)), layers=[((40, 24, 18), 2.0, 1.0, 1.0)]),
    'year': dict(font='serif_i', fill=((24, 20, 12), (24, 20, 12)), layers=[((240, 236, 190), 2.6, 2.4, 0.95)]),
    # like the letters of the US menus, for the words those do not have
    'white_caps': dict(font='flare', fill=((228, 222, 206), (222, 216, 200)), layers=[((41, 39, 33), 2.4, 0.9, 1.0)]),
    'yellow_caps': dict(font='flare', fill=((250, 206, 40), (244, 190, 30)), layers=[((90, 40, 0), 1.8, 1.0, 1.0)]),
    'grey_caps': dict(font='flare', fill=((206, 204, 200), (196, 194, 190)), layers=[((20, 20, 20), 1.8, 1.0, 1.0)]),
    'menu_caps': dict(font='flare', fill=((255, 246, 224), (240, 226, 200)), layers=[((56, 28, 10), 2.4, 0.9, 1.0)]),
    'title_caps': dict(font='flare', fill=(INK, BROWN), layers=[(CREAM, 3.2, 4.0, 0.75), (CREAM, 1.5, 0.8, 1.0)]),
    'big_caps': dict(font='flare', fill=((255, 255, 255), (255, 255, 255)), layers=[((20, 24, 40), 3.0, 4.0, 0.7)]),
    'glow_caps': dict(font='flare', fill=None, layers=[((255, 255, 255), 2.0, 2.2, 1.0)]),
    'glow': dict(font='serif', fill=None, layers=[((255, 255, 255), 2.0, 2.2, 1.0)]),
}
S = 4  # drawing is done this many times larger


def rows_of(im, box=None):
    """Bounding boxes of the text rows of a texture."""
    a = np.asarray(im)[:, :, 3] > 40
    x0, y0, x1, y1 = box or (0, 0, im.width, im.height)
    a = a[y0:y1, x0:x1]
    on, out, y = a.any(1), [], 0
    while y < len(on):
        if on[y]:
            e = y
            while e < len(on) and on[e]:
                e += 1
            xs = np.nonzero(a[y:e].any(0))[0]
            out.append((x0 + int(xs[0]), y0 + y, x0 + int(xs[-1]) + 1, y0 + e))
            y = e
        y += 1
    return out


def ink(crop):
    """Colour of an unoutlined label at its top and bottom."""
    p = np.asarray(crop).astype(np.float32)
    on = p[:, :, 3] > 200
    ys = np.nonzero(on)[0]
    if not len(ys):
        return None
    mid, y = np.median(ys), np.arange(p.shape[0])[:, None] + np.zeros(p.shape[:2])
    return np.median(p[on & (y <= mid)][:, :3], 0), np.median(p[on & (y >= mid)][:, :3], 0)


def erase(im, box, away=40, grow=2):
    """Removes a label drawn on a picture: the pixels that differ from the ground are filled
    in from their surroundings."""
    x0, y0, x1, y1 = box
    a = np.asarray(im).astype(np.float32).copy()
    p = a[y0:y1, x0:x1]
    ground = np.median(p.reshape(-1, 4), 0) if np.isscalar(away) else np.asarray(away[1], np.float32)
    bad = np.abs(p[:, :, :3] - ground[:3]).max(2) > (away if np.isscalar(away) else away[0])
    m = Image.fromarray((bad * 255).astype(np.uint8), 'L').filter(ImageFilter.MaxFilter(2 * grow + 1))
    bad = np.asarray(m) > 0
    known = ~bad
    if not known.any():
        return im
    q = np.where(known[..., None], p, np.median(p[known], 0))
    for _ in range(200):
        r = np.pad(q, ((1, 1), (1, 1), (0, 0)), 'edge')
        r = (r[:-2, 1:-1] + r[2:, 1:-1] + r[1:-1, :-2] + r[1:-1, 2:]) / 4
        q = np.where(bad[..., None], r, p)
    a[y0:y1, x0:x1] = q
    return Image.fromarray(np.clip(a + .5, 0, 255).astype(np.uint8), 'RGBA')


def write(im, text, box, style, align='center', em=20, cols=None):
    """One label into a rectangle, without clearing anything."""
    return merge(im, label(im.size, text, style, box, cols, align, em, box[2] - box[0]))


def paragraphs(im, box, text, em=21, step=25):
    """Wrapped text; *stars* mark the red parts, an empty line a gap."""
    x0, y0, x1, y1 = box
    f = ImageFont.truetype(FONTS['sans'], em * S)
    ink = Image.new('RGBA', ((x1 - x0) * S, (y1 - y0) * S), (0, 0, 0, 0))
    d, y, red, space = ImageDraw.Draw(ink), 0, False, f.getlength(' ')
    for line in text.split('\n'):
        x = 0
        for word in line.split():
            red ^= word.startswith('*')
            bare = word.strip('*')
            w = f.getlength(bare)
            if x + w > ink.width:
                x, y = 0, y + step * S
            d.text((x, y), bare, font=f, fill=(112, 14, 14, 255) if red else (22, 19, 15, 255))
            x += w + space
            red ^= word.endswith('*')
        y += step * S
    assert y <= ink.height, ('text too long', y // S, y1 - y0)
    small = ink.convert('RGBa').resize((x1 - x0, y1 - y0), Image.BOX).convert('RGBA')
    lab = Image.new('RGBA', im.size, (0, 0, 0, 0))
    lab.paste(small, (x0, y0))
    return merge(im, lab)


def shape(size, lines, font='serif'):
    """White text as a mask: lines are (text, centre x or (right edge,), capital middle y, em, max width)."""
    W, H = size
    out = Image.new('L', (W * S, H * S), 0)
    for text, x, y, em, maxw in lines:
        f = ImageFont.truetype(FONTS[font], int(round(em * S)))
        if f.getlength(text) / S * .8 > maxw:
            em *= maxw / (f.getlength(text) / S * .8)
        m, base, cap = text_mask(text, font, em, maxw)
        left = x[0] * S - m.width if isinstance(x, tuple) else x * S - m.width / 2
        layer = Image.new('L', out.size, 0)
        layer.paste(m, (int(left), int(y * S - base + cap / 2)))
        out = ImageChops.lighter(out, layer)
    return np.asarray(out.resize((W, H), Image.BOX)).astype(np.float32) / 255


def text_mask(text, font, size, maxw, track=0):
    """Text at S times size, squeezed to maxw: a mask, and the height of a capital."""
    f = ImageFont.truetype(FONTS[font], int(round(size * S)))
    w = int(f.getlength(text)) + S * 4
    cap = f.getbbox('H', anchor='ls')
    m = Image.new('L', (w, int(size * S * 1.6)), 0)
    base = int(size * S * 1.15)
    ImageDraw.Draw(m).text((S * 2, base), text, font=f, fill=255, anchor='ls', stroke_width=round(size * S / 70) if font == 'flare' else 0)
    bb = m.getbbox()
    m = m.crop((bb[0], 0, bb[2], m.height))
    if m.width > maxw * S:
        m = m.resize((max(1, int(maxw * S)), m.height), Image.LANCZOS)
    return m, base, -cap[1]


def label(size_wh, text, style, box, fill_cols, align, em, maxw, limit=0.78, k=1):
    """An RGBA picture the size of the texture with one label where the original was.
    k: the picture is this many times larger than the game's, and so are outline and halo."""
    st = STYLES[style]
    W, H = size_wh
    x0, y0, x1, y1 = box
    f = ImageFont.truetype(FONTS[st['font']], int(round(em * S)))
    natural = f.getlength(text) / S
    if natural * limit > maxw:
        em *= maxw / (natural * limit)
    m, base, cap = text_mask(text, st['font'], em, maxw)
    tw, th = m.width / S, m.height / S
    x = x0 if align == 'left' else x1 - tw if align == 'right' else (x0 + x1) / 2 - tw / 2
    y = (y0 + y1) / 2 - (base - cap / 2) / S
    pad = 12 * k
    # work on a small canvas around the label
    cx0, cy0 = max(0, int(x) - pad), max(0, int(y0) - pad)
    cx1, cy1 = min(W, int(x + tw) + pad + 1), min(H, int(y1) + pad)
    canvas = Image.new('L', ((cx1 - cx0) * S, (cy1 - cy0) * S), 0)
    canvas.paste(m, (int(round((x - cx0) * S)), int(round((y - cy0) * S))))
    fill = np.asarray(canvas).astype(np.float32) / 255
    cols = fill_cols or st['fill']
    hh = fill.shape[0]
    cap_top, cap_bot = (y + (base - cap) / S - cy0) * S, (y + base / S - cy0) * S
    t = np.clip((np.arange(hh) - cap_top) / max(1, cap_bot - cap_top), 0, 1)[:, None, None]
    rgb, a = np.zeros(fill.shape + (3,), np.float32), np.zeros(fill.shape, np.float32)

    def over(c, al):
        nonlocal rgb, a
        na = al + a * (1 - al)
        rgb = np.where(na[..., None] > 1e-4, (c * al[..., None] + rgb * (a * (1 - al))[..., None]) / np.maximum(na, 1e-4)[..., None], c)
        a = na
    outside = distance(fill < .5, 6 * S * k) / S
    for c, grow, blur, strong in st['layers']:
        edge = np.clip(grow * k + .5 - outside, 0, 1)
        edge = blurred(edge, blur * k * S / 2)
        over(np.asarray(c, np.float32) + np.zeros_like(rgb), np.clip(edge * strong * 1.15, 0, 1))
    if cols is None:  # only the halo
        a = a * (1 - fill * .55)
    else:
        top, bot = (np.asarray(v, np.float32) for v in cols)
        over(top + (bot - top) * t + np.zeros_like(rgb), fill)
    # premultiplied reduction to the texture's own size
    n = lambda v: v.reshape(hh // S, S, fill.shape[1] // S, S, -1).mean((1, 3))
    al = n(a[..., None])
    c = n(rgb * a[..., None]) / np.maximum(al, 1e-4)
    px = np.concatenate([np.clip(c, 0, 255), al * 255], 2) + .5
    full = Image.new('RGBA', (W, H), (0, 0, 0, 0))
    full.paste(Image.fromarray(px.astype(np.uint8), 'RGBA'), (cx0, cy0))
    return full


def clear(im, box, keep=None):
    """Blanks a rectangle but leaves the colours, so nothing dark bleeds in at the edges."""
    a = np.asarray(im).copy()
    x0, y0, x1, y1 = box
    a[y0:y1, x0:x1, 3] = 0
    return Image.fromarray(a, 'RGBA')


def relabel(im, texts, style, align='left', em=None, maxw=None, rows=None, box=None, cols=None, pitch=None):
    """Replaces the rows of a texture by texts, top to bottom (None = leave that row alone)."""
    rs = rows or rows_of(im, box)
    if pitch:  # fixed grid (first top, step): rows may touch or be split
        rs = []
        for i in range(len(texts)):
            y = pitch[0] + i * pitch[1]
            b = (box[0] if box else 0, y, box[2] if box else im.width, min(im.height, y + pitch[1]))
            sub = np.asarray(im.crop(b))[:, :, 3] > 40
            ys, xs = np.nonzero(sub)
            rs.append((b[0] + int(xs.min()), y + int(ys.min()), b[0] + int(xs.max()) + 1, y + int(ys.max()) + 1) if len(ys) else None)
    assert len(rs) == len(texts), ('rows', len(rs), 'texts', len(texts), rs[:40])
    real = [r for r, t in zip(rs, texts) if r and t is not None]
    wide = maxw or max(r[2] - r[0] for r in real)
    new = im
    todo = []
    for r, t in zip(rs, texts):
        if r is None or t is None:
            continue
        todo.append((r, t, ink(im.crop(r)) if cols == 'auto' else cols))
        new = clear(new, (max(0, r[0] - 3), max(0, r[1] - 2), min(im.width, r[2] + 3), min(im.height, r[3] + 2)))
    height = float(np.median([r[3] - r[1] for r in real]))
    em = em or height * .86
    mid = lambda r: (r[1] + r[3]) / 2
    paint = lambda em, shift: [label(im.size, t, style, (r[0], mid(r) + shift - height / 2, r[2], mid(r) + shift + height / 2),
                                     c, align, em, wide) for r, t, c in todo]
    # keep the rows on one line even where a character was short
    labs, shift = paint(em, 0), 0
    if len(real) > 1:
        # The game cuts the rows out of the sheet. English letters hang lower than Chinese ones: what leaves the
        # room the originals took is cut off and appears in the row below.
        up, down = max(mid(r) - r[1] for r in real) + 1, max(r[3] - mid(r) for r in real) + 1
        for _ in range(3):
            top, bottom = inked(labs, [mid(r) for r, _, _ in todo])
            if top <= up and bottom <= down:
                break
            if top + bottom > up + down:
                em *= max(.8, (up + down) / (top + bottom))
                labs = paint(em, 0)
                top, bottom = inked(labs, [mid(r) for r, _, _ in todo])
            shift = min(0, down - bottom) or max(0, top - up)
            labs = paint(em, shift)
            top, bottom = inked(labs, [mid(r) for r, _, _ in todo])
    for lab in labs:
        new = merge(new, lab)
    return new


def inked(labs, mids):
    """How far the labels reach above and below the middle of their rows."""
    top = bottom = 0
    for lab, m in zip(labs, mids):
        ys = np.nonzero((np.asarray(lab)[:, :, 3] > 24).any(1))[0]
        if len(ys):
            top, bottom = max(top, m - ys[0]), max(bottom, ys[-1] + 1 - m)
    return top, bottom


def merge(base, lab):
    """Label over base; where the label is empty the base stays exactly as it is."""
    b, l = np.asarray(base).astype(np.float32), np.asarray(lab).astype(np.float32)
    la, ba = l[:, :, 3:] / 255, b[:, :, 3:] / 255
    a = la + ba * (1 - la)
    c = np.where(a > 0, (l[:, :, :3] * la + b[:, :, :3] * ba * (1 - la)) / np.maximum(a, 1e-4), b[:, :, :3])
    out = np.where(la > 0, np.concatenate([c, a * 255], 2) + .5, b)
    return Image.fromarray(np.clip(out, 0, 255).astype(np.uint8), 'RGBA')
