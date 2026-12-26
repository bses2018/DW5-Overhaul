"""Draws src\\launcher.ico: our own sign, a golden plate on a clouded sky with a brush-stroke 5. Nothing is taken from the game."""
import math
import os

from PIL import Image, ImageDraw, ImageFilter

N = 1024


def main():
    im = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((24, 24, N - 24, N - 24), 150, fill=(0x7D, 0x48, 0x23, 255))
    d.rounded_rectangle((52, 52, N - 52, N - 52), 126, fill=(0xB9, 0x88, 0x5F, 255))
    d.rounded_rectangle((74, 74, N - 74, N - 74), 108, fill=(0x2F, 0x27, 0x21, 255))
    inner = Image.new('L', (N, N), 0)
    ImageDraw.Draw(inner).rounded_rectangle((74, 74, N - 74, N - 74), 108, fill=255)
    # sky above, ground below, a pale horizon
    back = Image.new('RGBA', (N, N))
    b = ImageDraw.Draw(back)
    for y in range(N):
        t = y / N
        c = [(0x9C + (0xC2 - 0x9C) * t * 1.4, 0x98 + (0xC0 - 0x98) * t * 1.4, 0x84 + (0xAE - 0x84) * t * 1.4), (0x5D * (1.5 - t), 0x4F * (1.5 - t), 0x43 * (1.5 - t))][t > 0.66]
        b.line((0, y, N, y), fill=tuple(int(min(255, v)) for v in c) + (255,))
    b.rectangle((0, int(N * 0.66) - 7, N, int(N * 0.66)), fill=(0xF4, 0xF1, 0xE8, 255))
    # a swirl of smoke
    s = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    sd = ImageDraw.Draw(s)
    for k in range(900):
        a = k / 900 * 5.2 * math.pi
        r, w = 40 + a * 24, 26 * math.sin(math.pi * min(1, k / 860)) + 3
        x, y = 300 + math.cos(a) * r, 330 + math.sin(a) * r * 0.8
        sd.ellipse((x - w, y - w, x + w, y + w), fill=(0x4C, 0x48, 0x39, 150))
    back.alpha_composite(s.filter(ImageFilter.GaussianBlur(5)))
    im.paste(back, (0, 0), inner)
    # the 5: a bar, a stem and a bow as strokes that swell and thin out
    def strokes(grow):
        m = Image.new('L', (N, N), 0)
        q = ImageDraw.Draw(m)
        def dab(x, y, r):
            r += grow
            q.ellipse((x - r, y - r, x + r, y + r), fill=255)
        for k in range(300):
            t = k / 299
            dab(415 + 330 * t, 268 - 26 * math.sin(t * 2.6), 50 - 22 * t)
        for k in range(300):
            t = k / 299
            dab(425 - 38 * t, 268 + 235 * t, 46 - 12 * t)
        for k in range(700):
            t = k / 699
            a = math.radians(-128 + 268 * t)
            dab(505 + 205 * math.cos(a), 618 + 180 * math.sin(a), 30 + 38 * math.sin(math.pi * min(1, t * 1.06)) - 16 * t)
        return m
    im.paste((0xF6, 0xF2, 0xE4, 255), (0, 0), strokes(20).filter(ImageFilter.GaussianBlur(9)))
    ink = Image.new('RGBA', (N, N))
    g = ImageDraw.Draw(ink)
    for y in range(N):
        t = min(1, max(0, (y - 230) / 600))
        g.line((0, y, N, y), fill=(int(0x12 + (0x8E - 0x12) * t), int(0x0D + (0x32 - 0x0D) * t), int(0x09 + (0x14 - 0x09) * t), 255))
    im.paste(ink, (0, 0), strokes(0))
    out = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'src', 'launcher.ico')
    im.resize((256, 256), Image.LANCZOS).save(out, sizes=[(n, n) for n in (16, 20, 24, 32, 40, 48, 64, 128, 256)])
    return im, out


if __name__ == '__main__':
    import sys
    im, out = main()
    if len(sys.argv) > 1:
        w = Image.new('RGB', (560, 280), (40, 40, 44))
        x = 10
        for n in (256, 64, 48, 32, 24, 16):
            q = im.resize((n, n), Image.LANCZOS)
            w.paste(q, (x, 10), q)
            x += n + 12
        w.save(sys.argv[1])
    print(out)
