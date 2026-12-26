"""The small portraits (speech boxes, health bars, lists) in high resolution: build/hd/<crc>_128x128.dds.

The PC release enlarged them from the disc's 48x64 to 72x96. Here the disc's own pictures go through Real-ESRGAN, twice, once
mirrored, and through a second, softer model; the mean of these is then corrected until it gives the original again when it is
scaled down. So the faces stay who they are, and single wrong eyes or teeth, which one run alone draws, are averaged away.
Run it after profiles.py. The names go to build/hd_portraits.txt, which hd_labels.py spares.
  hd_portraits.py <realesrgan-ncnn-vulkan.exe>"""
import os
import shutil
import sys
import time
import zlib
import numpy as np
from PIL import Image, ImageOps
import hd_labels as hd
import hd_run as R
from dw5fmt import pc_archive, xl_archive
from profiles import body_at
from textures import tim2

DISC = {0x82A: 1, 0x866: 25, 0x867: 26, 0x86C: None}
# PC entry: entry of Xtreme Legends. The officers' profiles are better pictures on the PC, some with other clothes.
MODELS = {'realesrgan-x4plus': .7, 'realesr-animevideov3': .3}
LIST = os.path.join(R.ROOT, 'hd_portraits.txt')
CACHE = os.path.join(hd.CACHE, 'portraits')
W, H, K = 72, 96, 4                                      # as shown in a picture of 128x128


def parts(d, tag):
    o = d.find(tag)
    while o >= 0:
        yield o
        o = d.find(tag, o + 4)


def pictures():
    """(entry, number, DXT5 data of the PC, picture of the disc)"""
    for e, x in DISC.items():
        new = hd.built(e)
        d, u = open(new, 'rb').read() if os.path.exists(new) else pc_archive().read(e), x and xl_archive().read(x)
        pc = []
        for o in parts(d, b'GT1G'):
            at, w, h, kind = body_at(d[o:o + 4096])
            assert kind == 8
            if (w, h) == (128, 128):
                pc.append(d[o + at:o + at + w * h])
        disc = [tim2(u[o:]) for o in parts(u, b'TIM2')] if x else [shown(p) for p in pc]
        assert len(pc) == len(disc), (hex(e), len(pc), len(disc))
        for n, (p, q) in enumerate(zip(pc, disc)):
            assert q.size in ((48, 64), (W, H))
            yield e, n, p, clean(q)


def shown(data):
    return Image.frombytes('RGBA', (128, 128), data, 'bcn', 3).crop((0, 0, W, H))


def small(im):
    a = np.asarray(im.resize((24, 32), Image.BOX), np.float32)
    return (a[..., :3] * a[..., 3:] / 255).ravel()


def resized(a, size, how):
    return np.stack([np.asarray(Image.fromarray(a[..., k]).resize(size, how)) for k in range(a.shape[2])], 2)


def corrected(big, original, turns=6):
    for _ in range(turns):
        e = original - resized(big, original.shape[1::-1], Image.BOX)
        big = big + resized(e, big.shape[1::-1], Image.BICUBIC)
    return np.clip(big, 0, 255)


def clean(im):
    """The rim of a head is darkened towards black, which would become a line around it: it takes the colour of the solid
    part beside it where that is brighter. Only the outermost two pixels, the soft ends at the shoulders are wider."""
    a = np.asarray(im).astype(np.float32)
    c, al = a[..., :3], a[..., 3]
    solid = al > 245
    fill, have = c * solid[..., None], solid.copy()
    for _ in range(2):
        s, k = np.zeros_like(c), np.zeros(al.shape, np.float32)
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                m = np.pad(have, 1)[1 + dy:1 + dy + al.shape[0], 1 + dx:1 + dx + al.shape[1]]
                v = np.pad(fill, ((1, 1), (1, 1), (0, 0)))[1 + dy:1 + dy + al.shape[0], 1 + dx:1 + dx + al.shape[1]]
                s, k = s + v * m[..., None], k + m
        new = ~have & (k > 0)
        fill[new] = s[new] / k[new][:, None]
        have = have | new
    brighter = have & ~solid & (fill.sum(2) > c.sum(2))
    out = np.where(brighter[..., None], fill, c)
    return Image.fromarray(np.concatenate([out, a[..., 3:]], 2).round().astype(np.uint8), 'RGBA')


def sources(im):
    """Colours (carried on into the see-through part) and alpha, each also mirrored."""
    a = Image.fromarray(np.stack([np.pad(np.asarray(im.getchannel('A')), hd.PAD)] * 3, 2))
    c = hd.bleed(im)
    return {'c': c, 'cm': ImageOps.mirror(c), 'a': a, 'am': ImageOps.mirror(a)}


def ask(im):
    n = hd.name_of(im)
    for k, s in sources(im).items():
        f = '%s_%s.png' % (n, k)
        if not all(os.path.exists(os.path.join(CACHE, m, f)) for m in MODELS):
            s.save(os.path.join(CACHE, 'in', f))


def large(im):
    n, g, out = hd.name_of(im), hd.PAD * 4, []
    src = sources(im)
    for k in 'ca':
        total = 0
        for m, share in MODELS.items():
            for mirrored in (False, True):
                p = Image.open(os.path.join(CACHE, m, '%s_%s%s.png' % (n, k, 'm' * mirrored))).convert('RGB')
                total = total + np.asarray(ImageOps.mirror(p) if mirrored else p, np.float32) * share / 2
        total = corrected(total, np.asarray(src[k], np.float32))
        out.append(total[g:-g, g:-g])
    c, a = out[0], out[1].mean(2, keepdims=True)
    a = np.clip((a - 3) * 255 / 249, 0, 255)
    im = resized(np.concatenate([c, a], 2), (W * K, H * K), Image.LANCZOS)
    return Image.fromarray(np.clip(im + .5, 0, 255).astype(np.uint8), 'RGBA')


def make(job):
    e, n, data, disc = job
    big = large(disc)
    # The same person in the same place, against what the PC game shows.
    was, now = small(shown(data)), small(big)
    sheet = Image.new('RGBA', (128 * K, 128 * K))
    sheet.paste(big, (0, 0))
    return e, n, float(np.abs(was - now).mean()), hd.save(sheet, zlib.crc32(data), 128, 128)


if __name__ == '__main__':
    tool, t0 = sys.argv[1], time.time()
    for d in ('in', *MODELS):
        os.makedirs(os.path.join(CACHE, d), exist_ok=True)
    os.makedirs(hd.OUT, exist_ok=True)
    for f in os.listdir(os.path.join(CACHE, 'in')):
        os.remove(os.path.join(CACHE, 'in', f))
    R.tell(group='small portraits')
    R.wait(hd.CACHE)
    R.room()
    for m in MODELS:                        # what a stopped run left half written is asked for again
        for f in os.listdir(os.path.join(CACHE, m)):
            if not R.size_of(os.path.join(CACHE, m, f)):
                os.remove(os.path.join(CACHE, m, f))
    jobs = list(pictures())
    with R.Pool(8) as ex:
        list(ex.map(ask, [j[3] for j in jobs], chunksize=16))
        n = len(os.listdir(os.path.join(CACHE, 'in')))
        print(len(jobs), 'portraits,', n, 'files to enlarge, %.0f s' % (time.time() - t0), flush=True)
        if n:
            for m in MODELS:
                of_m = os.path.join(CACHE, 'in_' + m)       # each model has its own waiting list
                os.makedirs(of_m, exist_ok=True)
                for f in os.listdir(of_m):
                    os.remove(os.path.join(of_m, f))
                for f in os.listdir(os.path.join(CACHE, 'in')):
                    if not os.path.exists(os.path.join(CACHE, m, f)):
                        try:
                            os.link(os.path.join(CACHE, 'in', f), os.path.join(of_m, f))
                        except OSError:                     # a drive without second names
                            shutil.copyfile(os.path.join(CACHE, 'in', f), os.path.join(of_m, f))
                left, said = R.upscale(tool, of_m, os.path.join(CACHE, m), m, (hd.CACHE,), '2:2:4')
                if left:
                    R.tell(state='broken', text=' / '.join(said)[-300:])
                    raise SystemExit('%d pictures could not be enlarged: %s' % (len(left), ' / '.join(said)[-800:]))
        R.wait(hd.CACHE)
        done = []
        for d in ex.map(make, jobs, chunksize=8):
            done.append(d)
            if len(done) % 20 == 0 or len(done) == len(jobs):
                R.tell(work='lay', part=len(done) / len(jobs))
    names = {d[3] for d in done}
    old = set(open(LIST).read().split()) if os.path.exists(LIST) else set()
    for f in old - names:
        if os.path.exists(os.path.join(hd.OUT, f)):
            os.remove(os.path.join(hd.OUT, f))
    open(LIST, 'w').write('\n'.join(sorted(names)))
    print('furthest from the PC\'s own:', ['%x.%d %.1f' % d[:3] for d in sorted(done, key=lambda d: -d[2])[:8]])
    print(len(names), 'files, %.0f MB, %.0f s' % (sum(os.path.getsize(os.path.join(hd.OUT, f)) for f in names) / 1e6, time.time() - t0))
    R.tell(done='portraits', pictures=len(names))
