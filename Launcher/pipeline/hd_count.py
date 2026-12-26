"""What there is to do for a pack: every picture with its group, the megapixels the upscaler gets for it and the size of its file.

  hd_count.py <folder with linkdata> [<the Empires port's folder game\\files>]

First the redrawn ones (their names go to redrawn.txt, which hd_world.py leaves out), then the listings of both games, always DW5's
before that of Empires, which has to know what is the same. The answer is <DW5_HD>/count.json:
  {"key", "pictures": {name: [group, megapixels, bytes]}}, groups as the makers name them; those of Empires begin with "empires "."""
import json, os, sys, time, zlib
import hd_run as R
import hd_world as H
sys.path.insert(1, os.path.join(R.HERE, 'modes'))
VERSION = 2


def stored(w, h, k, tw, th, world, five):
    """Size of the file for a picture of w x h: first level tw x th, as finish() and hd_labels.save() store it."""
    n = 128
    while True:
        n += ((tw + 3) // 4) * ((th + 3) // 4) * (16 if five else 8)
        if (tw == 1 and th == 1) or (not world and tw <= w):
            return n
        tw, th = max(1, tw // 2), max(1, th // 2)


def padded(w, h, pad=H.PAD):
    return (w + 2 * pad) * (h + 2 * pad) / 1e6


def one(job):
    """The pictures of one entry of an archive."""
    root, items, empires = job
    if empires:
        import hd_empires as E
        E.ours()
    r = []
    for key, what, a in H.out_of(root, items):
        g, (_, w, h), kind = H.G[what[0]], key, H.alpha_kind(a)
        if what[0] == 'effects' and H.detail(a) < 8:
            r.append((H.name_of(key), None))
            continue
        twice = 2 if g['alpha'] == 'm' and kind == 'varies' else 1
        r.append((H.name_of(key), [('empires ' if empires else '') + what[0], padded(w, h) * twice, stored(w, h, g['k'], w * g['k'], h * g['k'], g.get('world'), kind != 'full')]))
    return r


class Asked:
    """In place of the first round of hd_labels.ask: only counts."""

    def __init__(self):
        self.seen = {}

    def __call__(self, im, factor):
        import hd_labels as hd
        from PIL import Image
        size, im = im.size, im.crop(hd.filled(im))
        self.seen[hd.name_of(im)] = 2 * padded(*im.size)
        return Image.new('RGBA', (round(size[0] * factor[0]), round(size[1] * factor[1])), (90, 90, 90, 255))


def labels(entry):
    import hd_labels as hd
    names, asked = {}, Asked()
    for crc, w, h, k, paint in hd.painters(entry):
        n = H.name_of((crc, w, h))
        if n in names:
            continue
        a, b = k if isinstance(k, tuple) else (k, k)
        names[n] = stored(w, h, k, w * a, h * b, 0, True)
        keep = hd.da.K, hd.da.LARGE, hd.da.REDRAWN, hd.ask
        hd.da.K, hd.da.LARGE, hd.da.REDRAWN, hd.ask = k, asked, None, asked
        try:
            paint()
        except Exception as e:          # hd_labels.py says so itself later
            print('%d %s: %s: %s' % (entry, n, type(e).__name__, str(e)[:200]))
        hd.da.K, hd.da.LARGE, hd.da.REDRAWN, hd.ask = keep
    return names, asked.seen


def modes(job):
    import hd_labels as hd
    import hd_modes as M
    kind, j = job
    keep, hd.ask = hd.ask, Asked()
    try:
        if kind == 'page':
            from video import Video, frame_g1t
            M.page((j, False))
            v = Video(M.secs(M.raw(65))[0][1])
            im = v.frame(j)
            data, w, h = frame_g1t(im if im.size == (512, 512) else im.resize((512, 512), M.Image.BICUBIC)), 512, 512
        else:
            e, i, q, t, scale = j
            im = M.tim(t, 0, q)
            if im.getchannel('A').getextrema()[1] == 0:
                return {}, {}
            M.one((*j, False))
            w, h, data = M.sheet(im, scale)
        return {H.name_of((zlib.crc32(data), w, h)): stored(w, h, 4, w * 4, h * 4, 0, True)}, hd.ask.seen
    finally:
        hd.ask = keep


def redrawn(ex):
    """{name: [group, megapixels, bytes]}: the upscaler's work of a group is spread evenly over its pictures."""
    import hd_labels as hd
    import hd_portraits as S
    import hd_modes as M
    out = {}

    def add(group, rounds):
        names, seen = {}, {}
        for n, s in rounds:
            names.update(n)
            seen.update(s)
        for n, size in names.items():
            out.setdefault(n, [group, sum(seen.values()) / len(names), size])
    ids = hd.entries()
    R.tell(count='labels')
    add('labels', ex.map(labels, ids))
    R.tell(count='small portraits')
    size, two = stored(128, 128, 4, 512, 512, 0, True), {}
    for e, n, data, disc in S.pictures():
        two['%08x_128x128' % zlib.crc32(data)] = disc
    different = {hd.name_of(d): d.size for d in two.values()}
    add('small portraits', [({n: size for n in two}, {n: 4 * padded(*s) for n, s in different.items()})])
    R.tell(count='destiny')
    add('destiny', ex.map(modes, [('one', j) for j in M.jobs()] + [('page', k) for k in range(8)], chunksize=4))
    return out


def world(root, every, leave, ex, empires=False):
    import collections
    by = collections.defaultdict(list)
    for k, w in every.items():
        if H.name_of(k) not in leave:
            by[w[1:3]].append((k, w))
    out, skipped = {}, []
    for i, found in enumerate(ex.map(one, [(root, v, empires) for v in by.values()], chunksize=4)):
        if i % 20 == 0:
            R.tell(counting=i, of=len(by))
        for n, what in found:
            if what:
                out[n] = what
            else:
                skipped.append(n)
    return out, skipped


if __name__ == '__main__':
    root, other, t0 = sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else '', time.time()
    for d in ('hd', 'hd_pack', 'hd_pack_work', 'hd_empires', 'hd_empires_work'):
        os.makedirs(os.path.join(R.ROOT, d), exist_ok=True)
    keep, old = os.path.join(R.ROOT, 'count.json'), {}
    if os.path.exists(keep):
        old = json.load(open(keep))
    R.tell(count='listing')
    every = H.listing(root)
    key = [VERSION, zlib.crc32(repr(sorted(every)).encode()), os.environ.get('DW5_HD_KEY', '')]
    print('listed, %.0f s' % (time.time() - t0), flush=True)
    with R.Pool(8) as ex:
        if old.get('key') == key:
            pictures = {n: w for n, w in old['pictures'].items() if not w[0].startswith('empires ')}
        else:
            for f in ('skipped.txt', 'failed.txt'):
                if os.path.exists(os.path.join(R.ROOT, f)):
                    os.remove(os.path.join(R.ROOT, f))
            pictures = redrawn(ex)
            print('redrawn: %d, %.0f s' % (len(pictures), time.time() - t0), flush=True)
            with open(os.path.join(R.ROOT, 'redrawn.txt'), 'w') as t:
                t.write('\n'.join(sorted(pictures)))
            more, skipped = world(root, every, pictures, ex)
            pictures.update(more)
            R.note('skipped.txt', skipped)
        print('Dynasty Warriors 5: %d, %.0f s' % (len(pictures), time.time() - t0), flush=True)
    if other:
        import hd_empires as E
        R.tell(count='empires')
        E.ours()
        with R.Pool(8, E.ours) as ex:
            theirs = E.listing(other, ex)
            stamp = zlib.crc32(repr(sorted(theirs)).encode())
            if old.get('key') == key and old.get('empires') == stamp:
                pictures.update({n: w for n, w in old['pictures'].items() if w[0].startswith('empires ')})
            else:
                there = E.shared()
                more, _ = world(other, theirs, there, ex, True)
                # one picture can be in both listings under one name only when it is shared: those have been left out
                pictures.update({n: w for n, w in more.items() if n not in pictures})
        print('with Empires: %d, %.0f s' % (len(pictures), time.time() - t0), flush=True)
    with open(keep + '.new', 'w') as t:
        json.dump({'key': key, 'empires': stamp if other else None, 'pictures': pictures}, t)
    os.replace(keep + '.new', keep)
    R.tell(done='count', pictures=len(pictures))
