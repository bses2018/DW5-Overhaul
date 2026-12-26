"""The menu words in high resolution: build/hd/<crc>_<w>x<h>.dds, which the DLL shows in place of the pictures
build_textures.py has put into the archive (run that first). The US pictures are enlarged four times by
Real-ESRGAN and laid out by the same recipes (disc_art.py) on sheets four times as large as the game's. The words in the
typeface of the menus are not enlarged but set again from clean outlines (letters.py, relabel.py). Last, battle titles, officers' names
and verdicts get the disc's own outlines (hd_outline.py).
  python hd_labels.py <realesrgan-ncnn-vulkan.exe> [entry ...]"""
import hashlib, os, struct, sys, time, zlib
import numpy as np
from PIL import Image, ImageChops, ImageFilter
import build_textures as bt
import disc_art as da
import hd_outline
import hd_run as R
import letters
import relabel as words
import title
from dw5fmt import *
from textures import *

OUT = os.path.join(R.ROOT, 'hd')
CACHE = os.path.join(R.ROOT, 'hd_cache')  # <hash>_c.png, _a.png in 'in' and 'out'
MODEL, PAD = 'realesrgan-x4plus', 8
BIG = {(1, 5): 2}  # already 2.25 times the US size: half as much more is enough
REDRAWN = {(1, 5): (5, 2.25), (1, 6): (6, 1.5)}  # the main menu, from clean outlines (letters.py): part of the disc, size of the PC's
# The PC game's own pictures with English words, which stay as they are.
OWN = [(1, 3, 0), (1, 4, 0), (1, 10, 0), (1, 10, 1), (2, 11, 0), (3, 2, 0), (4, 10, 0), (4, 15, 0), (5, 6, 0), (6, 10, 0),
       (8, 9, 0), (9, 17, 0), (9, 18, 0), (9, 19, 0), (10, 5, 0), (15, 8, 0)]


def row(x, y, w, h, n):
    return [(x + w * i, y, x + w * (i + 1), y + h) for i in range(n)]


# The pieces of the battle's sheet as the game draws them (places in recorded frames, their neighbours in the same rows).
# They touch: enlarged as one picture each takes over the rim of the next one, and what has to join on fades out.
HUD = (row(0, 192, 12, 12, 3) + row(0, 204, 12, 12, 3) + row(0, 216, 12, 12, 3) + [(36, 192, 60, 216), (192, 24, 288, 120),
       (0, 228, 84, 312), (84, 228, 228, 264), (0, 312, 144, 444), (264, 156, 288, 180), (252, 192, 264, 216), (252, 216, 264, 228),
       (264, 252, 300, 288)] + row(84, 264, 48, 48, 3) + [(228, 264, 240, 282), (240, 264, 252, 282), (252, 264, 264, 282)] +
       row(228, 288, 24, 24, 3) + row(144, 312, 15, 24, 10) + [(288, 444, 300, 456), (288, 456, 294, 460), (300, 456, 312, 468),
       (336, 456, 360, 480)] + row(324, 480, 12, 24, 3) + [(x, y, z, w) for x, z in ((360, 384), (396, 408), (408, 420))
       for y, w in ((396, 426), (426, 456), (456, 480), (480, 504))] + row(0, 492, 36, 36, 8) + row(0, 528, 36, 36, 8) +
       row(0, 564, 60, 72, 10) + [(600, 564, 720, 636)] + row(0, 636, 72, 84, 10) + [(720, 624, 768, 672), (720, 672, 768, 720)])
ENDS = [(360, y, 384, z) for y, z in ((396, 426), (426, 456), (456, 480), (480, 504))]  # the slanted left ends of the gauges
CELLS = {(2089, 0, 0): HUD, (2089, 0, 1): HUD}
WORDS = [(264, 180, 372, 216), (264, 216, 372, 252), (60, 192, 252, 228)]  # YES, NO and TIME LEFT lie right beside a piece: nothing may reach into them

def slanted(big, small, k):
    """The end of a gauge: its slope is one clean line, but the game's picture has it in steps and the upscaler keeps them.
    Averaged along the slope, except at the corners."""
    a = np.asarray(small)[:, :, 3]
    inside = [y for y in range(1, len(a) - 1) if a[y, -1] == 0 and a[:y, -1].any() and a[y + 1:, -1].any()]
    inside = [y for y in inside if a[y].any()]
    if len(inside) < 5:
        return big
    edge = [a.shape[1] - 1 - np.argmax(a[y, ::-1] > 0) + a[y, a.shape[1] - 1 - np.argmax(a[y, ::-1] > 0)] / 255 for y in inside]
    slope = np.polyfit(inside, edge, 1)[0]
    b = np.asarray(big).astype(np.float32)
    b = np.dstack([b[:, :, :3] * b[:, :, 3:] / 255, b[:, :, 3]])
    out, top, bottom, xs = b.copy(), inside[0] * k, (inside[-1] + 1) * k - 1, np.arange(b.shape[1])
    for y in range(top, bottom + 1):
        reach = min(3 * k, y - top, bottom - y)
        rows = []
        for t in range(-reach, reach + 1):
            x = np.clip(xs + slope * t, 0, len(xs) - 1.001)
            i = x.astype(int)
            f = (x - i)[:, None]
            rows.append(b[y + t, i] * (1 - f) + b[y + t, i + 1] * f)
        out[y] = np.mean(rows, 0)
    al = np.maximum(out[:, :, 3:], 1)
    return Image.fromarray(np.clip(np.dstack([out[:, :, :3] * 255 / al, out[:, :, 3]]) + .5, 0, 255).astype(np.uint8))


def alone(sheet, whole, cells, k):
    """The pieces of a sheet, each enlarged by itself with its edges carried on, over the sheet that was enlarged as one."""
    for x, y, z, w in WORDS:                    # words come here later; what the neighbours have shed into it goes
        sheet.paste((0, 0, 0, 0), (x * k, y * k, z * k, w * k))
    for box in cells:
        c = np.asarray(whole.crop(box))
        if not c[:, :, 3].any():
            continue
        big = da.LARGE(Image.fromarray(np.pad(c, ((PAD, PAD), (PAD, PAD), (0, 0)), 'edge')), (k, k))
        if box in ENDS and da.LARGE is large:
            inner = [PAD * k, PAD * k, big.width - PAD * k, big.height - PAD * k]
            big.paste(slanted(big.crop(inner), Image.fromarray(c), k), inner[:2])
        # One texel more where nothing lies beside it: what is sampled at the rim is still the piece.
        x, y, z, w = box
        free = lambda b: not any(b[0] < o[2] and o[0] < b[2] and b[1] < o[3] and o[1] < b[3] for o in cells + WORDS) and (
            not np.asarray(whole.crop(b))[:, :, 3].any())
        l, r = int(x > 0 and free((x - 1, y, x, w))), int(z < whole.width and free((z, y, z + 1, w)))
        big = big.crop(((PAD - l) * k, PAD * k, big.width - (PAD - r) * k, big.height - PAD * k))
        sheet.paste(big, ((x - l) * k, y * k))
    return sheet


def name_of(im):
    return hashlib.sha1(im.tobytes() + repr(im.size).encode()).hexdigest()[:20]


def bleed(im, reach=16):
    """The colours carried on into the see-through part, without its alpha."""
    a = np.pad(np.asarray(im).astype(np.float32), ((PAD, PAD), (PAD, PAD), (0, 0)))
    f = a[:, :, 3] > 24
    c = a[:, :, :3] * f[..., None]
    if not f.any():
        return Image.fromarray(np.zeros(c.shape, np.uint8))
    rest = (c * a[:, :, 3:]).sum((0, 1)) / a[:, :, 3][f].sum()
    for _ in range(reach):
        s, k = np.zeros_like(c), np.zeros(f.shape, np.float32)
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                s += np.roll(c, (dy, dx), (0, 1))
                k += np.roll(f, (dy, dx), (0, 1))
        m = ~f & (k > 0)
        c[m] = s[m] / k[m][:, None]
        f = f | m
    c[~f] = rest
    return Image.fromarray(np.clip(c + .5, 0, 255).astype(np.uint8))


def filled(im):
    """The part with something in it: the empty rest need not go through the upscaler."""
    return im.getchannel('A').getbbox() or (0, 0, 4, 4)


def ask(im, factor):
    """First round: notes what has to be enlarged."""
    size, im = im.size, im.crop(filled(im))
    n = name_of(im)
    if not all(os.path.exists(os.path.join(CACHE, 'out', n + e)) for e in ('_c.png', '_a.png')):
        p = os.path.join(CACHE, 'in', n)
        if not os.path.exists(p + '_a.png'):
            bleed(im).save(p + '_c.png')
            a = np.pad(np.asarray(im.getchannel('A')), PAD)
            Image.fromarray(np.stack([a] * 3, 2)).save(p + '_a.png')
    return Image.new('RGBA', (round(size[0] * factor[0]), round(size[1] * factor[1])), (90, 90, 90, 255))


def edges(im):
    """0 to 1: where a picture (padded, normal size) has the edge of a letter and not just a soft change."""
    hi, lo = np.asarray(im.filter(ImageFilter.MaxFilter(3))), np.asarray(im.filter(ImageFilter.MinFilter(3)))
    d = hi.astype(np.float32) - lo
    d = d.max(2) if d.ndim == 3 else d
    w = np.clip((d - 60) / 50, 0, 1)
    return Image.fromarray((w * w * (3 - 2 * w) * 255).astype(np.uint8)).filter(ImageFilter.MaxFilter(3))


def mixed(sharp, source, where):
    """The upscaler draws steps and specks into glows and shadows: away from the letters they are enlarged softly."""
    size = sharp.size
    soft = source.filter(ImageFilter.GaussianBlur(0.9)).resize(size, Image.BICUBIC)
    where = where.resize(size, Image.BICUBIC).filter(ImageFilter.GaussianBlur(3))
    return Image.composite(sharp, soft, where)


def glow(im):
    """White all over, and hardly anywhere solid: the light behind a word that lies in a picture of its own."""
    p = np.asarray(im).reshape(-1, 4)
    seen = p[p[:, 3] > 24]
    return len(seen) > 0 and seen[:, :3].min() >= 240 and (seen[:, 3] > 250).mean() < 0.1


def large(im, factor):
    whole, size, box = im, im.size, filled(im)
    im = im.crop(box)
    p = os.path.join(CACHE, 'out', name_of(im))
    c, a = Image.open(p + '_c.png').convert('RGB'), Image.open(p + '_a.png').convert('L')
    al = np.asarray(a).astype(np.float32)
    al = np.clip((al - 3) * 255 / 249, 0, 255).astype(np.uint8)  # black and white come out a little grey
    colour, alpha = bleed(im), Image.fromarray(np.pad(np.asarray(im.getchannel('A')), PAD))
    letters = edges(colour)
    # Next to letters that stand out by their colour the alpha is only their glow.
    near = letters.filter(ImageFilter.MaxFilter(13))
    a = mixed(Image.fromarray(al), alpha, ImageChops.multiply(edges(alpha), ImageChops.invert(near)))
    # Hairs around the letters: in the see-through part the colours are always the soft ones.
    solid = Image.fromarray(np.clip((np.asarray(alpha).astype(np.float32) - 150) * 255 / 80, 0, 255).astype(np.uint8))
    c = mixed(c, colour, ImageChops.multiply(letters, solid))
    if glow(im):
        a = alpha.filter(ImageFilter.GaussianBlur(0.7)).resize(a.size, Image.BICUBIC)
    c.putalpha(a)
    assert c.size == ((im.width + 2 * PAD) * 4, (im.height + 2 * PAD) * 4), (p, c.size, im.size)
    art, c = c, Image.new('RGBA', (size[0] * 4, size[1] * 4), (0, 0, 0, 0))
    c.paste(art, ((box[0] - PAD) * 4, (box[1] - PAD) * 4))  # with the soft end of the glow, which goes on beyond the box
    return words.redrawn(whole, c if factor == (4, 4) else enlarge(c, (factor[0] / 4, factor[1] / 4)), factor)


def tidy():
    """Takes what is finished off the waiting list, also after a run that was cut off."""
    return sorted(R.settle(os.path.join(CACHE, 'in'), os.path.join(CACHE, 'out')))


def enlarged(tool):
    """What the first round asked for goes through the upscaler."""
    left, said = R.upscale(tool, os.path.join(CACHE, 'in'), os.path.join(CACHE, 'out'), MODEL, (CACHE,), '1:1:2')
    if left:
        R.tell(state='broken', text=' / '.join(said)[-300:])
        sys.exit('%d pictures could not be enlarged: %s' % (len(left), ' / '.join(said)[-800:]))


def encoded(im):
    w, h = im.size
    b = np.asarray(im).reshape(h // 4, 4, w // 4, 4, 4).swapaxes(1, 2).reshape(-1, 16, 4)
    out = np.zeros((len(b), 16), np.uint8)
    idx = np.nonzero(b[:, :, 3].max(1) > 2)[0]
    for i in range(0, len(idx), 1 << 15):
        k = idx[i:i + (1 << 15)]
        out[k] = dxt5(b[k])
    return out.tobytes()


def halved(im):
    """Half the size, the colours weighted by their alpha."""
    a = np.asarray(im).astype(np.float32)
    h, w = a.shape[:2]
    a = a.reshape(h // 2, 2, w // 2, 2, 4)
    al = a[..., 3:]
    s = al.sum((1, 3))
    c = np.where(s > 0, (a[..., :3] * al).sum((1, 3)) / np.maximum(s, 1), a[..., :3].mean((1, 3)))
    return Image.fromarray(np.clip(np.concatenate([c, s / 4], 2) + .5, 0, 255).astype(np.uint8), 'RGBA')


def levels(im, w):
    """The picture and its halves down to the size of the game's own: smaller than that, neighbours on a sheet would
    run into each other. For screens with fewer pixels than the picture has."""
    all_ = [im]
    while all_[-1].width > w:
        all_.append(halved(all_[-1]))
    return all_


def put(n, data, folder=None):
    folder = folder or OUT
    new = os.path.join(folder, '%s.%d.new' % (n, os.getpid()))  # two processes can come to the same picture
    with open(new, 'wb') as f:
        f.write(data)
    for left in range(50, -1, -1):  # never written in place: a test copy shares the old file
        try:
            os.replace(new, os.path.join(folder, n))
            break
        except PermissionError:
            if not left:
                raise
            time.sleep(0.1)


def save(im, crc, w, h, folder=None):
    small = levels(im, w)
    n = '%08x_%dx%d.dds' % (crc, w, h)
    head = struct.pack('<4s7I44x', b'DDS ', 124, 0xA1007, im.height, im.width, im.width * im.height, 0, len(small))
    head += struct.pack('<2I4s5I', 32, 4, b'DXT5', 0, 0, 0, 0, 0) + struct.pack('<5I', 0x401008, 0, 0, 0, 0)
    assert len(head) == 128
    put(n, head + b''.join(encoded(s) for s in small), folder)
    return n


def painters(entry):
    """(crc, w, h, k, function -> the large picture) of every picture with words in an entry."""
    done = unpack_any(entry)
    if entry in bt.SLOTS:
        other, words = bt.SLOTS[entry]
        us, new = unpack_slots(xl_archive().read(other)), unpack_slots(open(built(entry), 'rb').read())
        old = unpack_slots(pc_archive().read(entry))
        for part in words:
            for a, b, was in zip(us, new, old):
                (o, e), (p, q) = part_at(b, part), part_at(a, part)
                if b[o:o + 4] != b'GT1G':
                    continue
                t = Pack(b[o:e])
                x, y, w, h, _ = t.at[0, 0]
                yield zlib.crc32(t.data[x:y]), w, h, 4, lambda art=a[p:q], size=(w, h): bt.disc_art(entry, part, art, size)
        return
    old, new = Pack(unpack(bt.source(entry))), Pack(done)
    for key in [(p, i) for e, p, i in da.ART if e == entry]:
        k = BIG.get((entry, key[0]), 4)
        x, y, w, h, _ = new.at[key]
        make = da.ART[(entry, *key)]
        if make is title.small:  # shown wider than high: the sheet the other way round
            yield zlib.crc32(new.data[x:y]), w, h, (8, 2), lambda: (
                title.picture(w * 8, h * 2, large(title.disc_logo(), (4, 4))) if da.LARGE is large else
                ask(title.disc_logo(), (4, 4)) and Image.new('RGBA', (w * 8, h * 2)))
            continue
        if entry in (2089, 2148, 2149):
            make(old.image(key))  # finds the palettes
        blank = Image.new('RGBA', (w * k, h * k), (0, 0, 0, 0))
        keeps = entry in (2089, 2148, 2149, 2160) or (entry == 3 and key[0] in (9, 10))

        def paint(key=key, k=k, make=make, keeps=keeps, blank=blank):
            if (entry, key[0]) in REDRAWN and da.LARGE is large:
                part, size = REDRAWN[entry, key[0]]
                art = letters.page(part, size * k)
                blank.paste(art.crop((0, 0, min(art.width, blank.width), min(art.height, blank.height))), (0, 0))
                return blank
            if not keeps:
                return make(blank)
            base = da.LARGE(old.image(key), (k, k))
            return make(alone(base, old.image(key), CELLS[entry, *key], k) if (entry, *key) in CELLS else base)
        yield zlib.crc32(new.data[x:y]), w, h, k, paint
    for package, index, texts, *_ in bt.SPEC.get(entry, []):
        if (entry, package, index) in da.ART or texts is bt.no_captions:
            continue
        x, y, w, h, _ = new.at[package, index]
        yield zlib.crc32(new.data[x:y]), w, h, 4, lambda key=(package, index): da.LARGE(new.image(key), (4, 4))
    for e, *key in OWN:
        if e == entry:
            assert (e, *key) not in da.ART
            x, y, w, h, _ = new.at[tuple(key)]
            yield zlib.crc32(new.data[x:y]), w, h, 4, lambda key=tuple(key): da.LARGE(new.image(key), (4, 4))


def part_at(d, k):
    n = u32(d, 0)[0]
    s = u32(d, 4, n)
    o = align(4 + 4 * n, 16) + 16 * sum(s[:k])
    return o, o + 16 * s[k]


def built(entry):
    return os.path.join(bt.OUT, 'entries_tex', '%04d.bin' % entry)


def unpack_any(entry):
    return None if entry in bt.SLOTS else unpack(open(built(entry), 'rb').read())


def run(job):
    entry, final, later = job  # later: what hd_outline.py draws over the enlarged one
    names, bad = set(), []
    for crc, w, h, k, paint in painters(entry):
        if (crc, w, h) in names:
            continue
        names.add((crc, w, h))
        keep = da.K, da.LARGE, da.REDRAWN
        da.K, da.LARGE, da.REDRAWN = k, large if final else ask, words if final else None
        try:
            im = paint()
            assert im.size == ((w * k[0], h * k[1]) if isinstance(k, tuple) else (w * k, h * k)), (im.size, w, h, k)
            if final:
                save(im, crc, w, h, hd_outline.PLAIN if '%08x_%dx%d.dds' % (crc, w, h) in later else OUT)
        except Exception as e:
            bad.append('%d %08x: %s: %s' % (entry, crc, type(e).__name__, str(e)[:300]))
        da.K, da.LARGE, da.REDRAWN = keep
    return entry, ['%08x_%dx%d.dds' % n for n in names], bad


def entries():
    return sorted(set(bt.SPEC) | set(bt.SLOTS) | {k[0] for k in da.ART} | {k[0] for k in OWN})


LAID = os.path.join(CACHE, 'laid.txt')  # the names of all pictures, once everything but the outlines is done


def only_outlines():
    """After a run of the launcher that was stopped in the last step: the names, when nothing else is missing."""
    try:
        with open(LAID) as t:
            key, *names = t.read().splitlines()
    except (OSError, ValueError):
        return None
    if not os.environ.get('DW5_HD') or key != os.environ.get('DW5_HD_KEY', '') or set(names) - set(os.listdir(OUT)) - hd_outline.waiting():
        return None
    return set(names)


if __name__ == '__main__':
    tool, t = sys.argv[1], time.time()
    every = entries()
    only = '-c' in sys.argv  # only collect
    ids = [int(a) for a in sys.argv[2:] if a != '-c'] or every
    for d in (OUT, hd_outline.PLAIN, os.path.join(CACHE, 'in'), os.path.join(CACHE, 'out')):
        os.makedirs(d, exist_ok=True)
    R.tell(group='labels')
    names, bad, rounds = set(), [], (False, True)
    laid = only_outlines() if ids == every and not only else None
    if laid:
        names, rounds = laid, ()
    else:
        if ids == every and not only:  # all of them come again
            for n in ['laid.txt'] + [os.path.join('plain', n) for n in os.listdir(hd_outline.PLAIN)]:
                if os.path.exists(os.path.join(CACHE, n)):
                    os.remove(os.path.join(CACHE, n))
        tidy()
        for n in os.listdir(os.path.join(CACHE, 'in')):  # what is needed is asked for again
            os.remove(os.path.join(CACHE, 'in', n))
        letters.fitted()  # once, before there are several processes
        R.tell(work='letters', part=.4)
        words.rows()
        R.tell(work='letters', part=1)
        later = frozenset(j[0] for j in hd_outline.jobs())
    before = 0  # share of the pictures that is finished without the outlines
    for final in rounds:
        R.wait(CACHE)
        R.room()
        with R.Pool(min(3, len(ids))) as pool:
            for i, (entry, n, b) in enumerate(pool.map(run, [(e, final, later) for e in ids])):
                R.tell(work='lay' if final else 'collect', part=(i + 1) / len(ids), inside=before * (i + 1) / len(ids))
                bad += b
                names |= set(n)
        before = 1 - len(names & later) / max(1, len(names))
        print('%s: %.0f s' % ('laid out' if final else 'collected', time.time() - t), flush=True)
        if not final:
            todo = tidy()
            if only:
                print('\n'.join(sorted(set(bad))[:20]))
                sys.exit('%d waiting' % len(todo))
            if todo:
                enlarged(tool)
                print('%d pictures enlarged, %.0f s' % (len(todo), time.time() - t), flush=True)
    if ids == every and not laid and not bad:
        put('laid.txt', '\n'.join([os.environ.get('DW5_HD_KEY', ''), *sorted(names)]).encode(), CACHE)
    bad += hd_outline.run(before)
    if ids == every:  # files of earlier builds
        spare = set()  # those of the lost modes (modes/hd_modes.py), the portraits (hd_portraits.py)
        for other in ('hd_modes.txt', 'hd_portraits.txt'):
            spare |= R.names_in(other)
        for n in set(os.listdir(OUT)) - names - spare:
            if n.endswith('.dds'):
                os.remove(os.path.join(OUT, n))
    print('\n'.join(sorted(set(bad))[:20]))
    size = sum(os.path.getsize(os.path.join(OUT, n)) for n in names)
    print('%d pictures, %.0f MB, %d problems, %.0f s' % (len(names), size / 1e6, len(set(bad)), time.time() - t))
    R.tell(done='labels', pictures=len(names), bytes=size, problems=sorted(set(bad))[:20])
    sys.exit(bool(bad))
