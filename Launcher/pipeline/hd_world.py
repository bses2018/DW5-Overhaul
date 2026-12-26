"""Every other picture of the game in high resolution: build/hd_pack/<crc>_<w>x<h>.dds. What build/hd has already is left out.

  hd_world.py <realesrgan-ncnn-vulkan.exe> <folder with linkdata> <group ...|all> [-n 20: so many of each group] [-e entry,...]

The groups are worked through one after the other: written out, enlarged four times by the graphics card, put right against the
original (enlarging moves the colours a little and wipes away grain), made smaller again where 2x is enough, stored with smaller levels, cleared away.
A run that was cut off goes on where it stopped. Pictures of the 3D world keep their colours and alpha as they are, for alpha is
shine or the share of a second ground there; pictures of the menus get their colours carried on into the see-through part."""
import collections, ctypes as C, os, pickle, struct, sys, time, zlib
import numpy as np
from PIL import Image
import dw5fmt as f
import hd_run as R

HERE, BUILD = R.HERE, R.ROOT
OUT, WORK = (os.path.join(BUILD, os.environ.get('DW5_HD_OUT', 'hd_pack') + x) for x in ('', '_work'))  # another name: a trial
PAD, MODEL = 8, 'realesrgan-x4plus'
AVX2 = C.windll.kernel32.IsProcessorFeaturePresent(40) and not os.environ.get('DW5_HD_PLAIN')  # PF_AVX2_INSTRUCTIONS_AVAILABLE
T = C.CDLL(os.path.join(HERE, 'texcook.dll' if AVX2 else 'texcook_sse.dll'))
P = lambda a: a.ctypes.data_as(C.c_void_p)

G = collections.OrderedDict([  # scale; alpha: m through the model, f filtered; wrap: repeats; world: colours and alpha apart, all levels
    ('officers', dict(k=4, alpha='f', world=1, calm=1, grain=(.5, 0), of=lambda e: 543 <= e <= 757)),
    ('soldiers', dict(k=4, alpha='f', world=1, calm=1, grain=(.5, 0), of=lambda e: 758 <= e <= 812 or 884 <= e <= 1048)),
    ('created', dict(k=4, alpha='f', world=1, calm=1, grain=(.5, 0), of=lambda e: 813 <= e <= 883 or 1049 <= e <= 1258)),
    ('horses', dict(k=4, alpha='f', world=1, calm=1, grain=(.5, 0), of=lambda e: 1259 <= e <= 1560)),
    ('weapons', dict(k=4, alpha='f', world=1, calm=1, grain=(.5, 0), of=lambda e: e in (1561, 2089, 2097))),
    ('stages', dict(k=4, alpha='m', world=1, wrap=1, calm=1, grain=(.7, .7), of=lambda e: 1562 <= e <= 2088)),
    ('effects', dict(k=4, alpha='m', world=1, of=lambda e: e == 2147)),
    ('portraits', dict(k=2, alpha='m', of=lambda e: e in (2090, 2150, 2151, 2155, 2156, 2162, 2164, 2166))),
    ('cards', dict(k=2, alpha='m', of=lambda e: e in (2091, 2152, 2153, 2154, 2159, 2163))),
    ('maps', dict(k=4, alpha='m', of=lambda e: e == 2169)),
    ('paintings', dict(k=4, alpha='m', calm=1, of=lambda e: False)),
    ('menus', dict(k=2, alpha='m', of=lambda e: e <= 542 or 2092 <= e <= 2170)),
    ('films', dict(k=2, alpha='m', calm=1, of=lambda e: False)),
    ('modes', dict(k=2, alpha='m', of=lambda e: False))])


# Pictures as large as the screen, or stretched over much of it: battlefields, Legend Mode's bands and paintings, Musou Mode's faces,
# maps of China.
SCENES = {('LINKDATA', 2168): (512, 512), ('LINKDATA', 2165): (1024, 1024), ('LINKDATA', 6): (1024, 512), ('LINKDATA', 15): (1024, 512), ('LINKDATA', 18): (512, 512),
          ('LINKDATA', 19): (512, 256), ('LINKDATA', 23): (256, 128), ('LINKDATA', 3): (1024, 512), ('LINKDAT2', 5): (512, 512),
          ('LINKDAT2', 8): (512, 512), ('LINKDAT2', 10): (512, 512)}
FILMS = {('LINKDAT2', 6): (512, 256), ('LINKDAT2', 12): (512, 512), ('LINKDATA', 2161): (1024, 1024), ('LINKDATA', 2167): (1024, 1024)}  # and large stills


def group(name, e):
    return 'modes' if name == 'LINKDAT2' else next((g for g, s in G.items() if s['of'](e)), None)


def blocks(b):
    """The parts of an entry, unpacked."""
    if b.find(b'LZP2') < 0:
        return [b]
    r, o = [b] if b[:4] != b'LZP2' else [], b.find(b'LZP2')
    while o >= 0:
        if f.u32(b, o + 4)[0] == f.LZ_VER:
            try:
                r.append(f.unpack(b[o:o + 16 + f.u32(b, o + 12)[0]]))
            except Exception:
                pass
        o = b.find(b'LZP2', o + 4)
    return r


def textures(d):
    """(bytes of the first level, w, h, format, levels) of every picture."""
    o = d.find(b'GT1G')
    while o >= 0:
        size, table, n = struct.unpack_from('<3I', d, o + 8)
        if d[o + 4:o + 8] in (b'0300', b'0200') and n <= 4096 and table <= size:
            for x in struct.unpack_from('<%dI' % n, d, o + table):
                a = o + table + x
                w, h, k = 1 << (d[a + 2] & 15), 1 << (d[a + 2] >> 4), d[a + 1]
                if k in (6, 8):
                    yield d[a + 8:a + 8 + (w * h if k == 8 else w * h // 2)], w, h, k, d[a] >> 4
        o = d.find(b'GT1G', o + 4)


def archive(root, name):
    """With mods in the game its index leads to their pictures; DW5_HD_INDEX has the one without them."""
    p, own = os.path.join(root, name), os.path.join(os.environ.get('DW5_HD_INDEX', ''), name + '.IDX')
    return f.Archive(open(own if os.environ.get('DW5_HD_INDEX') and os.path.exists(own) else p + '.IDX', 'rb').read(), p + '.BIN')


def look(job):
    root, name, e = job
    a, r = archive(root, name), []
    if not a.entries[e][2]:
        return r
    for i, part in enumerate(blocks(a.read(e))):
        for n, (raw, w, h, k, levels) in enumerate(textures(part)):
            s = 16 if k == 8 else 8
            plain = len({raw[j:j + s] for j in range(0, len(raw), s)}) <= 2
            r.append(((zlib.crc32(raw), w, h), name, e, i, n, k, levels, plain))
    return r


def listing(root):
    """Every different picture once: {key: (group, archive, entry, part, number, format, levels)}. Kept beside the work."""
    keep = os.path.join(WORK, 'list.pkl')
    stamp = [(n, os.path.getsize(os.path.join(root, n)), int(os.path.getmtime(os.path.join(root, n)))) for n in ('LINKDATA.BIN', 'LINKDAT2.BIN')]
    if os.environ.get('DW5_HD_INDEX'):  # what mods add to the files changes nothing here
        stamp = [zlib.crc32(repr(archive(root, n).entries).encode()) for n in ('LINKDATA', 'LINKDAT2')]
    stamp += [list(G), SCENES, FILMS]
    if os.path.exists(keep):
        s, r = pickle.load(open(keep, 'rb'))
        if s == stamp:
            return r
    jobs = [(root, n, e) for n in ('LINKDATA', 'LINKDAT2') for e in range(len(archive(root, n).entries))]
    r, order = {}, {g: i for i, g in enumerate(G)}
    with R.Pool(8) as ex:
        for i, found in enumerate(ex.map(look, jobs, chunksize=8)):
            if i % 50 == 0:
                R.tell(listing=i, of=len(jobs))
            sizes = [x[0][1:] for x in found]
            i = 0
            while i < len(found):  # twelve and more of one large size in a row: a moving background
                j = i
                while j < len(found) and sizes[j] == sizes[i]:
                    j += 1
                film = found[i][1] == 'LINKDATA' and found[i][2] <= 24 and j - i >= 12 and sizes[i][0] * sizes[i][1] >= 512 * 128
                for key, name, e, part, n, k, levels, plain in found[i:j]:
                    g = 'films' if film else group(name, e)
                    if SCENES.get((name, e)) == key[1:]:
                        g = 'paintings'
                    elif FILMS.get((name, e)) == key[1:]:
                        g = 'films'
                    if g and not plain and max(key[1:]) > 16 and (key not in r or order[g] < order[r[key][0]]):
                        r[key] = (g, name, e, part, n, k, levels)
                i = j
    pickle.dump((stamp, r), open(keep, 'wb'))
    return r


def name_of(key):
    return '%08x_%dx%d' % key


def padded(a, wrap):
    return np.pad(a, ((PAD, PAD), (PAD, PAD), (0, 0)), 'wrap' if wrap else 'edge')


def detail(a):
    """How much there is to see in an effect: soft glows have little, and enlarging them only adds specks."""
    l = a[..., :3].astype(np.float32).mean(2) * a[..., 3] / 255
    return float(np.abs(4 * l[1:-1, 1:-1] - l[:-2, 1:-1] - l[2:, 1:-1] - l[1:-1, :-2] - l[1:-1, 2:]).mean())


def original(raw, w, h, k):
    return np.array(Image.frombytes('RGBA', (w, h), raw, 'bcn', 3 if k == 8 else 1))


def out_of(root, items):
    """The pictures of one entry."""
    name, e = items[0][1][1:3]
    parts = blocks(archive(root, name).read(e))
    cache = {}
    for key, what in items:
        part, n = what[3:5]
        if part not in cache:
            cache[part] = list(textures(parts[part]))
        raw, w, h, k, _ = cache[part][n]
        assert zlib.crc32(raw) == key[0]
        yield key, what, original(raw, w, h, k)


def alpha_kind(a):
    v = a[..., 3]
    return 'full' if v.min() >= 252 else 'flat' if int(v.max()) - int(v.min()) <= 4 else 'varies'


def write(job):
    """First step: what the upscaler gets, and the original beside it."""
    root, items, folder = job
    skipped = []
    for key, what, a in out_of(root, items):
        g, p = G[what[0]], os.path.join(folder, 'in', name_of(key))
        if what[0] == 'effects' and detail(a) < 8:
            skipped.append(name_of(key))
            continue
        np.save(os.path.join(folder, 'own', name_of(key) + '.npy'), a)
        if not g.get('world') and alpha_kind(a) != 'full':
            a = a.copy()
            T.bleed(P(a), a.shape[1], a.shape[0])
        if not os.path.exists(os.path.join(folder, 'up', name_of(key) + '_c.png')):
            Image.fromarray(padded(a[..., :3], g.get('wrap'))).save(p + '_c.png', compress_level=1)
        if g['alpha'] == 'm' and alpha_kind(a) == 'varies' and not os.path.exists(os.path.join(folder, 'up', name_of(key) + '_a.png')):
            Image.fromarray(padded(np.repeat(a[..., 3:], 3, 2), g.get('wrap'))).save(p + '_a.png', compress_level=1)
    return skipped


def pillow(a, size, how):
    return np.asarray(Image.fromarray(a).resize(size, how))


def soft(a, wrap, how=Image.BICUBIC):
    """A single channel four times as large, without the upscaler."""
    h, w = a.shape
    g = np.pad(a, PAD, 'wrap' if wrap else 'edge')
    return pillow(g, ((w + 2 * PAD) * 4, (h + 2 * PAD) * 4), how)[PAD * 4:-PAD * 4, PAD * 4:-PAD * 4]


def settle(c, rgb, wrap, cells=4):
    """The enlarged picture gets the colours of the original back, over some four of its pixels and not pixel by pixel:
    held to each single one, the enlarged picture shows their squares and stairs again."""
    h, w = rgb.shape[:2]
    out = c.astype(np.float32)
    for i in range(3):
        small = np.asarray(Image.fromarray(out[..., i]).resize((w, h), Image.BOX))
        d = np.pad(rgb[..., i].astype(np.float32) - small, PAD, 'wrap' if wrap else 'edge')
        H, W = d.shape
        d = Image.fromarray(d).resize((max(1, W // cells), max(1, H // cells)), Image.BILINEAR).resize((W * 4, H * 4), Image.BICUBIC)
        out[..., i] += np.asarray(d)[PAD * 4:-PAD * 4, PAD * 4:-PAD * 4]
    return np.ascontiguousarray(np.clip(out + .5, 0, 255).astype(np.uint8))


def grain(c, rgb, wrap, back, finer):
    """Earth, stone and cloth are full of grain that the upscaler takes for noise and wipes away. Given back here: what is missing
    of the original, softly enlarged (back), and the same grain once more four times as fine, as strong as it was there (finer)."""
    from scipy.ndimage import gaussian_filter
    h, w = rgb.shape[:2]
    out = c.astype(np.float32)
    lost = rgb.astype(np.float32) - out.reshape(h, 4, w, 4, 3).mean((1, 3))
    for i in range(3):
        out[..., i] += back * soft(lost[..., i], wrap)
    if finer:
        l = lost.mean(2)
        much = np.sqrt(gaussian_filter(l * l, 3, mode='wrap' if wrap else 'nearest'))
        g = np.roll(np.tile(np.clip(l / np.maximum(much, 1), -2.5, 2.5), (4, 4)), (h // 3, w // 5), (0, 1))
        out += finer * (g * soft(np.minimum(much, np.median(much) * 1.5), wrap, Image.BILINEAR))[..., None]  # not where only an edge differs
    return np.ascontiguousarray(np.clip(out + .5, 0, 255).astype(np.uint8))


def edge_share(a, wrap):
    """0 to 1, four times as large: where alpha has an edge and not just a soft end. There the upscaler's is better."""
    from PIL import ImageFilter
    im = Image.fromarray(a)
    d = np.asarray(im.filter(ImageFilter.MaxFilter(3))).astype(np.float32) - np.asarray(im.filter(ImageFilter.MinFilter(3)))
    v = np.clip((d - 60) / 50, 0, 1)
    v = Image.fromarray((v * v * (3 - 2 * v) * 255).astype(np.uint8)).filter(ImageFilter.MaxFilter(3))
    return soft(np.asarray(v), wrap, Image.BILINEAR).astype(np.float32) / 255


def finish(job):
    """Second step: the file for the game."""
    key, what, folder = job
    s, (crc, w, h) = G[what[0]], key
    wrap, world, k = s.get('wrap'), s.get('world', 0), s['k']
    a = np.load(os.path.join(folder, 'own', name_of(key) + '.npy'))
    kind = alpha_kind(a)
    cut = lambda p: np.ascontiguousarray(np.asarray(Image.open(p).convert('RGB'))[PAD * 4:-PAD * 4, PAD * 4:-PAD * 4])
    c = cut(os.path.join(folder, 'up', name_of(key) + '_c.png')).copy()
    if c.shape != (h * 4, w * 4, 3):
        return key, 0, 'size %s' % (c.shape,)
    own = a.copy()
    if not world and kind != 'full':
        T.bleed(P(own), w, h)
    rgb = np.ascontiguousarray(own[..., :3])
    before = float(np.abs(pillow(c, (w, h), Image.BOX).astype(int) - rgb).mean())
    if s.get('calm'):
        c = settle(c, rgb, wrap)
        if s.get('grain'):
            c = grain(c, rgb, wrap, *s['grain'])
    else:
        T.correct(P(c), P(rgb), w, h, 3, 4, 2)
    after = float(np.abs(pillow(c, (w, h), Image.BOX).astype(int) - rgb).mean())
    al = np.ascontiguousarray(a[..., 3])
    if kind == 'full':
        big = np.full((h * 4, w * 4), 255, np.uint8)
    elif kind == 'flat':
        big = np.full((h * 4, w * 4), int(np.median(al)), np.uint8)
    else:
        big = soft(al, wrap)
        up = os.path.join(folder, 'up', name_of(key) + '_a.png')
        if s['alpha'] == 'm':
            m = np.clip((cut(up).astype(np.float32).mean(2) - 3) * 255 / 249, 0, 255)
            e = edge_share(al, wrap)
            big = np.clip(m * e + big * (1 - e) + .5, 0, 255).astype(np.uint8)
    im = np.ascontiguousarray(np.dstack([c, big]))
    W, H, five, weighted = w * 4, h * 4, kind != 'full', 0 if world else 1

    def half():
        nonlocal im, W, H
        o = np.empty((max(1, H // 2), max(1, W // 2), 4), np.uint8)
        T.halve(P(im), W, H, P(o), weighted)
        im, W, H = o, o.shape[1], o.shape[0]
    if k == 2:
        half()
    first, data, levels = (W, H), [], 0
    while True:
        o = np.empty(((H + 3) // 4) * ((W + 3) // 4) * (16 if five else 8), np.uint8)
        T.encode(P(im), W, H, int(five), weighted, P(o))
        data.append(o.tobytes())
        levels += 1
        # Sheets of the menus: smaller than the game's own, neighbours would run into each other.
        if (W == 1 and H == 1) or (not world and W <= w):
            break
        half()
    head = struct.pack('<4s7I44x', b'DDS ', 124, 0xA1007, first[1], first[0], len(data[0]), 0, levels)
    head += struct.pack('<2I4s5I', 32, 4, b'DXT5' if five else b'DXT1', 0, 0, 0, 0, 0) + struct.pack('<5I', 0x401008, 0, 0, 0, 0)
    assert len(head) == 128
    p = os.path.join(OUT, name_of(key) + '.dds')
    with open(p + '.new', 'wb') as t:
        t.write(head)
        t.writelines(data)
    os.replace(p + '.new', p)
    for n in ('own/%s.npy', 'up/%s_c.png', 'up/%s_a.png', 'in/%s_c.png', 'in/%s_a.png'):
        n = os.path.join(folder, n % name_of(key))
        if os.path.exists(n):
            os.remove(n)
    return key, os.path.getsize(p), '' if after < 6 else 'far from the original: %.1f, before %.1f' % (after, before)


def run(tool, root, name, todo, ex, t0):
    """One group, in helpings, so that not all of it lies about enlarged at the same time."""
    todo.sort(key=lambda x: (x[1][1], x[1][2]))
    size = count = i = at = 0
    bad, folder = [], os.path.join(WORK, name)
    for d in ('in', 'up', 'own'):
        os.makedirs(os.path.join(folder, d), exist_ok=True)
    R.tell(group=name, pictures=len(todo))
    while at < len(todo):
        R.wait(WORK)
        R.room()
        part, mp = [], 0
        while at < len(todo) and mp <= R.helping():
            part.append(todo[at])
            mp += todo[at][0][1] * todo[at][0][2] / 1e6
            at += 1
        i += 1
        by = collections.defaultdict(list)
        for x in part:
            by[x[1][1:3]].append(x)
        t = time.time()
        for skipped in ex.map(write, [(root, v, folder) for v in by.values()], chunksize=2):
            R.note('skipped.txt', skipped)
        R.tell(work='write', seconds=time.time() - t, mp=mp)
        t = time.time()
        left, said = R.upscale(tool, os.path.join(folder, 'in'), os.path.join(folder, 'up'), MODEL, (WORK,))
        gpu = time.time() - t
        ready = [x for x in part if os.path.exists(os.path.join(folder, 'own', name_of(x[0]) + '.npy'))]
        if left:
            bad.append('%d not enlarged: %s' % (len(left), ' / '.join(said)[-300:]))
            waiting = {n[:-6] for n in left}
            if len(waiting) >= len(ready):      # not one of them: it is not the picture
                R.tell(state='broken', text=' / '.join(said)[-300:])
                raise SystemExit('The upscaler could not enlarge a single picture: ' + ' / '.join(said)[-300:])
            R.note('failed.txt', [name_of(x[0]) for x in ready if name_of(x[0]) in waiting])
            ready = [x for x in ready if name_of(x[0]) not in waiting]
            for n in left:
                os.remove(os.path.join(folder, 'in', n))
        t = time.time()
        for key, n, note in ex.map(finish, [(k, w, folder) for k, w in ready], chunksize=4):
            size += n
            count += n > 0
            if not n:
                R.note('failed.txt', [name_of(key)])
            if note:
                bad.append('%s (entry %d): %s' % (name_of(key), dict(part)[key][2], note))
        R.tell(work='finish', seconds=time.time() - t, mp=mp, made=len(ready), group=name)
        print('%-10s %d of %d: %d of %d pictures, %.1f MP, card %.0f s, %.2f GB so far, %.0f s' % (
            name, at, len(todo), len(ready), len(part), mp, gpu, size / 1e9, time.time() - t0), flush=True)
        if at < len(todo):
            R.rest(time.time() - t + gpu)
    return count, size, bad


if __name__ == '__main__':
    a, few, only = sys.argv[1:], 0, None
    if '-n' in a:
        few = int(a.pop(a.index('-n') + 1)); a.remove('-n')
    if '-e' in a:
        only = {int(x) for x in a.pop(a.index('-e') + 1).split(',')}; a.remove('-e')
    tool, root, names = a[0], a[1], a[2:]
    t0 = time.time()
    for d in (OUT, WORK, os.path.join(BUILD, 'hd')):
        os.makedirs(d, exist_ok=True)
    every = listing(root)
    done = {n[:-4] for d in (OUT, os.path.join(BUILD, 'hd')) for n in os.listdir(d) if n.endswith('.dds')}
    # with the launcher also those that the other makers will redraw, that have nothing to enlarge, and that failed
    done |= R.left_out('redrawn.txt', 'skipped.txt', 'failed.txt')
    print('%d different pictures, %d done, %.0f s' % (len(every), sum(name_of(k) in done for k in every), time.time() - t0), flush=True)
    total = 0
    with R.Pool(8) as ex:
        for g in (G if names == ['all'] else names):
            todo = [(k, w) for k, w in every.items() if w[0] == g and name_of(k) not in done and (not only or w[2] in only)]
            todo = todo[::max(1, len(todo) // few)][:few] if few else todo
            if todo:
                count, size, bad = run(tool, root, g, todo, ex, t0)
                total += size
                print('%s: %d pictures, %.2f GB, %d notes, %.0f s' % (g, count, size / 1e9, len(bad), time.time() - t0), flush=True)
                print('\n'.join('  ' + b for b in bad[:12]), flush=True)
    print('done, %.2f GB, %.0f s' % (total / 1e9, time.time() - t0))
