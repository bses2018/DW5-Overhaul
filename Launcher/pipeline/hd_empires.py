"""The pictures that only Empires has, in high resolution: build/hd_empires/<crc>_<w>x<h>.dds. The others come from hd_world.py.

  hd_empires.py <realesrgan-ncnn-vulkan.exe> <the port's folder game\\files> <group ...|all> [-n 20] [-e entry,...]

Works as hd_world.py does; only the archives are the Xbox 360's (big-endian, bytes of each pair changed over)."""
import collections, ctypes, os, pickle, re, struct, sys, time, zlib
import numpy as np
import dw5fmt as f
import hd_run as R
import hd_world as H

OUT, WORK = (os.path.join(H.BUILD, os.environ.get('DW5_HD_EMPIRES', 'hd_empires') + x) for x in ('', '_work'))  # another name: a trial
SAME = os.environ.get('DW5_HD_SAME') or os.path.join(H.HERE, '..', 'empires', 'port', 'rexglue-sdk', 'src', 'graphics', 'd3d12', 'dw5_hd_same.inc')
G = collections.OrderedDict([
    ('stages', dict(k=4, alpha='m', world=1, wrap=1, calm=1, grain=(.7, .7), of=lambda e: 2100 <= e < 2700)),
    ('people', dict(k=4, alpha='f', world=1, calm=1, grain=(.5, 0), of=lambda e: 1600 <= e < 1900)),
    ('menus', dict(k=2, alpha='m', of=lambda e: e < 100 and e != 29)),
    ('modes', dict(k=2, alpha='m', of=lambda e: False)),
    ('pictures', dict(k=2, alpha='m', calm=1, of=lambda e: 2700 <= e < 2800)),
    ('films', dict(k=2, alpha='m', calm=1, of=lambda e: e == 29))])

SCENES = {('LINKDATA', 39): (1024, 512), ('LINKDATA', 47): (1024, 1024)}  # the battlefields behind the menu


def index(root, name):
    b = open(os.path.join(root, name + '.IDX'), 'rb').read()
    return [struct.unpack_from('>4I', b, 16 + 16 * i) for i in range(struct.unpack_from('>I', b, 4)[0])]


def parts_of(root, name, e):
    sector, _, size, _ = index(root, name)[e]
    if not size:
        return []
    with open(os.path.join(root, name + '.BIN'), 'rb') as t:
        t.seek(sector * 2048)
        d = t.read(size)
    r, p = [d] if d[:4] != b'LZP2' else [], d.find(b'LZP2')
    while p >= 0:
        n, z = struct.unpack_from('<2I', d, p + 8)
        try:
            r.append(f.unpack(d[p:p + 16 + z]))
        except Exception:
            if n < 1 << 28 and z <= len(d) - p - 16:
                o = ctypes.create_string_buffer(n)
                f._lz.lz_dec(d[p + 16:p + 16 + z], z, o, n)
                r.append(o.raw)
        p = d.find(b'LZP2', p + 4)
    return r


def textures(d):
    """(bytes of the first level as on the PC, w, h, format, levels) of every picture."""
    p = d.find(b'G1TG')
    while p >= 0:
        if p + 20 <= len(d):
            size, table, n = struct.unpack_from('>3I', d, p + 8)
            if table < 0x40 and 0 < n < 2000 and p + table + 4 * n <= len(d):
                # sheets of the officers: offsets that are not right; two DXT5 pictures of one size follow each other
                pair = d[p + table:p + table + 4] == bytes.fromhex('18000000') and n == 2
                for i in range(n):
                    q = p + table + struct.unpack_from('>I', d, p + table + 4 * i)[0]
                    if pair:
                        one = d[p + table + 8 + 2]
                        q = p + table + 8 + i * (8 + (1 << (one >> 4) + (one & 15)))
                    if q + 8 > len(d):
                        continue
                    w, h, k = 1 << (d[q + 2] >> 4), 1 << (d[q + 2] & 15), d[q + 1]
                    size = w * h if k == 8 else w * h // 2
                    if k in (6, 8) and min(w, h) >= 4 and q + 8 + size <= len(d):
                        yield np.frombuffer(d, '>u2', size // 2, q + 8).astype('<u2').tobytes(), w, h, k, 1
        p = d.find(b'G1TG', p + 4)


def look(job):
    root, name, e = job
    r = []
    for i, part in enumerate(parts_of(root, name, e)):
        for n, (raw, w, h, k, levels) in enumerate(textures(part)):
            s = 16 if k == 8 else 8
            plain = len({raw[j:j + s] for j in range(0, len(raw), s)}) <= 2
            r.append(((zlib.crc32(raw), w, h), name, e, i, n, k, levels, plain))
    return r


def out_of(root, items):
    name, e = items[0][1][1:3]
    parts, cache = parts_of(root, name, e), {}
    for key, what in items:
        part, n = what[3:5]
        if part not in cache:
            cache[part] = list(textures(parts[part]))
        raw, w, h, k, _ = cache[part][n]
        assert zlib.crc32(raw) == key[0]
        yield key, what, H.original(raw, w, h, k)


def ours():
    H.OUT, H.WORK, H.G, H.out_of = OUT, WORK, G, out_of


def listing(root, pool):
    keep = os.path.join(WORK, 'list.pkl')
    stamp = [os.path.getsize(os.path.join(root, n + '.BIN')) for n in ('LINKDATA', 'LINKDAT2')] + [list(G), SCENES]
    if os.path.exists(keep):
        s, r = pickle.load(open(keep, 'rb'))
        if s == stamp:
            return r
    r = {}
    jobs = [(root, n, e) for n in ('LINKDATA', 'LINKDAT2') for e in range(len(index(root, n)))]
    for i, found in enumerate(pool.map(look, jobs, chunksize=8)):
        if i % 50 == 0:
            R.tell(listing=i, of=len(jobs))
        for key, name, e, part, n, k, levels, plain in found:
            g = 'modes' if name == 'LINKDAT2' else next((g for g, s in G.items() if s['of'](e)), None)
            if SCENES.get((name, e)) == key[1:]:
                g = 'pictures'
            if g and not plain and max(key[1:]) > 16 and key not in r:
                r[key] = (g, name, e, part, n, k, levels)
    pickle.dump((stamp, r), open(keep, 'wb'))
    return r


def shared():
    """Names of pictures that hd or hd_pack has, there or under the PC's name."""
    have = {n[:-4] for d in ('hd', 'hd_pack') for n in (os.listdir(os.path.join(H.BUILD, d)) if os.path.isdir(os.path.join(H.BUILD, d)) else []) if n.endswith('.dds')}
    pc = os.path.join(H.BUILD, 'hd_pack_work', 'list.pkl')
    if os.path.exists(pc):
        have |= {H.name_of(k) for k in pickle.load(open(pc, 'rb'))[1]}
    name = lambda x: H.name_of((x >> 32, x >> 16 & 65535, x & 65535))
    for a, b in re.findall(r'\{(0x\w+), (0x\w+)\}', open(SAME).read()):
        if name(int(b, 16)) in have:
            have.add(name(int(a, 16)))
    return have


if __name__ == '__main__':
    a, few, only = sys.argv[1:], 0, None
    if '-n' in a:
        few = int(a.pop(a.index('-n') + 1)); a.remove('-n')
    if '-e' in a:
        only = {int(x) for x in a.pop(a.index('-e') + 1).split(',')}; a.remove('-e')
    tool, root, names = a[0], a[1], a[2:]
    ours()
    t0 = time.time()
    for d in (OUT, WORK):
        os.makedirs(d, exist_ok=True)
    total = 0
    with R.Pool(8, ours) as ex:
        every, there = listing(root, ex), shared()
        done = {n[:-4] for n in os.listdir(OUT) if n.endswith('.dds')} | R.left_out('skipped.txt', 'failed.txt')
        need = {k: w for k, w in every.items() if H.name_of(k) not in there}
        print('%d different pictures, %d only here, %d of them done, %.0f s' % (len(every), len(need), len(done), time.time() - t0), flush=True)
        for g, s in G.items():
            print('  %-9s %5d, %6.1f MP' % (g, sum(w[0] == g for w in need.values()), sum(k[1] * k[2] for k, w in need.items() if w[0] == g) / 1e6), flush=True)
        for g in (G if names == ['all'] else names):
            todo = [(k, w) for k, w in need.items() if w[0] == g and H.name_of(k) not in done and (not only or w[2] in only)]
            todo = todo[::max(1, len(todo) // few)][:few] if few else todo
            if todo:
                count, size, bad = H.run(tool, root, g, todo, ex, t0)
                total += size
                print('%s: %d pictures, %.2f GB, %d notes, %.0f s' % (g, count, size / 1e9, len(bad), time.time() - t0), flush=True)
                print('\n'.join('  ' + b for b in bad[:12]), flush=True)
    print('done, %.2f GB, %.0f s' % (total / 1e9, time.time() - t0))
