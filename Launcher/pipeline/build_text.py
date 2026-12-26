"""Build English versions of the PC text entries from the US Xtreme Legends disc.

usage: build_text.py [--only 46,25] [--check]
  --check  only prove that every PC entry rebuilds byte for byte
Writes build/entries/NNNN.bin, build/text_report.tsv and build/untranslated.tsv.
Never writes to the game's linkdata folder."""
import argparse, collections, hashlib, json, os, re, sys
from dw5fmt import *

OUT = os.path.join(os.environ['DW5_OUT'])
FMT = re.compile(rb'%[-0-9.]*[a-zA-Z%]')
VOICE = re.compile(rb'@(\d{4,5})$')
# message type, coloured speaker, then the whole line in quotes, then the voice id
SPEECH = re.compile(rb'(\d\d\x1b[A-Z].[^\x1b"]+\x1bR) ?"(.+)"((?:@\d+)?)', re.S)
SPEAKER = re.compile(rb'\d\d(\x1b(?:I.|[A-HJ-QS-Z]\d))')
ZH_DUMMY = ['エラー'.encode('cp932'), 'Ｄｕｍｍｙ'.encode('big5')]
EN_DUMMY = re.compile(rb'errorPMes|^54error|Dummy|\x83_\x83~')
BATTLES = {i: i + 59 for i in range(26, 113)}
BOXES = {3: 42, 5: 44, 6: 45, 9: 48, 13: 55, 15: 64}
PAIRS = {**BATTLES, **BOXES, 16: 75, 25: 84, 118: 177}
here = os.path.dirname(os.path.abspath(__file__))
OVERRIDES = {k: v.encode('ascii') if isinstance(v, str) else v for k, v in json.load(open(os.path.join(here, 'overrides.json'), encoding='utf8')).items()}
NAMES = json.load(open(os.path.join(here, 'officer_names.json'), encoding='utf8'))


class Picker:
    """Chooses the bytes for one string slot. The PC slot decides what is allowed."""

    def __init__(self, identity=False):
        self.identity, self.rows, self.used = identity, [], set()

    def __call__(self, key, zh, en):
        if self.identity:
            return zh
        out, why = self.choose(key, zh, en)
        if out is not zh and (m := SPEECH.fullmatch(out)):
            out = m[1] + b': ' + m[2] + m[3]
        self.rows.append((key, why, zh, en, out))
        return out

    @staticmethod
    def taken(v):
        """An exception is a text of ours, or a line of the player's disc from another place of entry 118 with some of it changed."""
        if isinstance(v, bytes):
            return v
        x = Picker.disc = getattr(Picker, 'disc', None) or xl_archive().read(PAIRS[118])
        out = table_read(x, u32(x, 0, 3)[v['table']])[v['line']]
        for a, b in v['change']:
            assert out.count(a.encode('latin1')) == 1, v
            out = out.replace(a.encode('latin1'), b.encode('ascii'))
        return out

    def choose(self, key, zh, en):
        if key in OVERRIDES:
            self.used.add(key)
            out = self.taken(OVERRIDES[key])
            assert FMT.findall(out) == FMT.findall(zh), key
            return out, 'override'
        if not zh:
            return zh, 'empty'
        if any(d in zh for d in ZH_DUMMY):
            return zh, 'placeholder'
        if en is None or not en or EN_DUMMY.search(en):
            return zh, 'UNTRANSLATED'
        if any(c > 126 or (c < 32 and c != 27) for c in en):
            return zh, 'UNTRANSLATED non-ascii'
        if FMT.findall(en) != FMT.findall(zh):
            return zh, 'UNTRANSLATED format codes'
        why = 'english'
        vz, ve = VOICE.search(zh), VOICE.search(en)
        if bool(vz) != bool(ve):
            return zh, 'UNTRANSLATED voice id missing'
        if vz and vz[1] != ve[1]:
            en, why = en[:ve.start()] + vz[0], 'english, PC voice id kept'
        if vz or re.match(rb'\d\d', zh):  # message lines start with a 2-digit type
            if zh[:2] != en[:2]:
                assert re.match(rb'\d\d', en), (key, zh, en)
                en, why = zh[:2] + en[2:], 'english, PC type code kept'
        cz, ce = SPEAKER.match(zh), SPEAKER.match(en)
        if vz and cz and ce and cz[1] != ce[1]:
            en, why = en[:2] + cz[1] + en[2 + len(ce[1]):], 'english, PC speaker colour kept'
        return en, why


def pad4(b):
    return b.ljust(align(len(b), 4), b'\0')


def merge(pick, key, zs, es, same_count=True):
    if same_count:
        assert len(zs) == len(es), (key, len(zs), len(es))
    return [pick('%s/%d' % (key, j), z, es[j] if j < len(es) else None) for j, z in enumerate(zs)]


def battle(pick, i, b, x):
    o, q = u32(b, 4, 5), u32(x, 4, 5)
    assert u32(b, 0)[0] == 5 and b[o[0]:o[2]] == x[q[0]:q[2]], 'battle script differs'
    s = [b[o[0]:o[1]], b[o[1]:o[2]]]
    for k in (2, 3):
        s.append(pad4(table_write(merge(pick, '%d/%d' % (i, k), table_read(b, o[k]), table_read(x, q[k]), False))))
    s.append(b[o[4]:])
    pos, offs = o[0], []
    for y in s:
        offs.append(pos)
        pos += len(y)
    return b[:4] + struct.pack('<5I', *offs) + b[24:o[0]] + b''.join(s)


def tables3(pick, i, b, x):
    o, q = list(u32(b, 0, 3)) + [len(b)], u32(x, 0, 3)
    s = [pad4(table_write(merge(pick, '%d/%d' % (i, k), table_read(b, o[k]), table_read(x, q[k])))) for k in range(3)]
    return struct.pack('<3I', 12, 12 + len(s[0]), 12 + len(s[0]) + len(s[1])) + b''.join(s)


def directory(items, base, pad_last=False):
    """(offset, size) pairs followed by 4-aligned blobs; size is unpadded."""
    pos, head, body = base, b'', b''
    for j, y in enumerate(items):
        head += struct.pack('<2I', pos, len(y))
        y = y if j == len(items) - 1 and not pad_last else pad4(y)
        body += y
        pos += len(y)
    return head, body


def shouts(pick, i, b, x):
    n = u32(b, 0)[0]
    secs = []
    for k in range(n):
        (o, l), (p, m) = u32(b, 4 + 8 * k, 2), u32(x, 4 + 8 * k, 2)
        s, t = b[o:o + l], x[p:p + m]
        if k == 7:
            secs.append(table_write(merge(pick, '%d/%d' % (i, k), table_read(s), table_read(t))))
            continue
        g = u32(s, 0)[0] // 8
        assert u32(t, 0)[0] // 8 == g
        subs = [table_write(merge(pick, '%d/%d/%d' % (i, k, j), table_read(s, u32(s, 8 * j)[0]), table_read(t, u32(t, 8 * j)[0]))) for j in range(g)]
        h, body = directory(subs, 8 * g, True)
        secs.append(h + body)
    h, body = directory(secs, 4 + 8 * n, True)
    return b[:4] + h + body


TEXT16 = (1, 4, 7, 8, 10, 15, 17, 19, 20, 21)


def shop(pick, i, b, x):
    n = u32(b, 0)[0] // 8
    assert u32(x, 0)[0] // 8 == n
    secs = []
    for k in range(n):
        (o, l), (p, m) = u32(b, 8 * k, 2), u32(x, 8 * k, 2)
        s, t = b[o:o + l], x[p:p + m]
        if k in TEXT16:
            s = bare_write(merge(pick, '%d/%d' % (i, k), bare_read(s), bare_read(t)))
        else:
            assert s == t, 'section %d differs' % k
        secs.append(s)
    h, body = directory(secs, 8 * n)
    return h + body


# same romanised name and same ID bytes: told apart by the biography, by the SHA-1 of its first letters
TIES = {'劉勳': (20, 'b1239f324635'), '劉循': (24, '2ea22963012b')}


def dic_match(pc, xl):
    """PC record -> XL record. DICH keeps one order; DICC is sorted per
    language, so records are matched by officer name plus the ID bytes."""
    if [r[0] for r in pc] == [r[0] for r in xl]:
        return list(range(len(pc)))
    ident = lambda r: r[0][:5] + r[0][6:]      # byte 5 is the sort heading
    where = collections.defaultdict(list)
    for j, r in enumerate(xl):
        where[r[1][:-1].decode('ascii'), ident(r)].append(j)
    out = []
    for r in pc:
        zh = r[1][:-1].decode('big5', 'replace')
        c = where[NAMES[zh], ident(r)]   # two names use Koei's own Big5 codes
        if zh in TIES:
            n, sha = TIES[zh]
            c = [j for j in c if hashlib.sha1(xl[j][3][:n]).hexdigest()[:12] == sha]
        assert len(c) == 1, ('ambiguous', r[1].decode('big5', 'replace'), c)
        out.append(c[0])
    assert len(set(out)) == len(pc) == len(xl)
    return out


def box(pick, i, b, x):
    P, X = box_read(unpack(b)), box_read(unpack(x))
    text = lambda L: [(j, y[:4]) for j, y in enumerate(L) if y[:4] == b'MESC' or y[:4] in DIC_FIELDS]
    assert text(P) == text(X), i      # image parts may differ in number
    for j, m in text(P):
        p, q = P[j], X[j]
        if m == b'MESC':
            P[j] = mesc_write(merge(pick, '%d/%d' % (i, j), mesc_read(p), mesc_read(q)))
        elif m in DIC_FIELDS:
            rp, rq = dic_read(p), dic_read(q)
            to = range(len(rp)) if pick.identity else dic_match(rp, rq)
            P[j] = dic_write(m, [[r[0]] + [pick('%d/%d/%d/%d' % (i, j, a, f), r[f][:-1], rq[c][f][:-1]) + b'\0'
                                           for f in range(1, len(r))] for a, (r, c) in enumerate(zip(rp, to))])
    return box_write(P)


def build(pick, i, b, x):
    if i in BATTLES: return battle(pick, i, b, x)
    if i == 118: return tables3(pick, i, b, x)
    if i == 25: return shouts(pick, i, b, x)
    if i == 16: return shop(pick, i, b, x)
    return box(pick, i, b, x)


def show(s, zh=False):
    return s.decode('big5' if zh else 'ascii', 'replace').replace('\x1b', '~').replace('\n', '\\n').replace('\t', ' ')


def main():
    a = argparse.ArgumentParser()
    a.add_argument('--only'); a.add_argument('--check', action='store_true')
    a = a.parse_args()
    ids = [int(v) for v in a.only.split(',')] if a.only else sorted(PAIRS)
    pc, xl = pc_archive(), xl_archive()
    os.makedirs(os.path.join(OUT, 'entries'), exist_ok=True)
    pick, sizes = Picker(), []
    for i in ids:
        b, x = pc.read(i), xl.read(PAIRS[i])
        same = build(Picker(True), i, b, x)
        if same != unpack(b):
            sys.exit('entry %d does not rebuild byte for byte; stopping' % i)
        if a.check:
            continue
        d = build(pick, i, b, x)
        again = build(Picker(True), i, d if b[:4] != b'LZP2' else pack(d), x)   # reads back cleanly
        assert again == d, i
        e = pack(d) if b[:4] == b'LZP2' else d
        assert unpack(e) == d
        open(os.path.join(OUT, 'entries', '%04d.bin' % i), 'wb').write(e)
        sizes.append((i, len(unpack(b)), len(d)))
    print('%d entries rebuild byte for byte from their own strings' % len(ids))
    if a.check:
        return
    if not a.only:
        assert pick.used == set(OVERRIDES), set(OVERRIDES) - pick.used
    for name, rows in (('text_report', pick.rows), ('untranslated', [r for r in pick.rows if r[1].startswith('UNTR')])):
        with open(os.path.join(OUT, name + '.tsv'), 'w', encoding='utf-8-sig', newline='\n') as f:
            f.write('slot\tresult\tchinese\tenglish source\twritten\n')
            for k, why, z, e, o in rows:
                f.write('%s\t%s\t%s\t%s\t%s\n' % (k, why, show(z, True), show(e or b''), show(o) if o is not z else ''))
    for why, n in collections.Counter(r[1] for r in pick.rows).most_common():
        print('%6d  %s' % (n, why))
    big = max(sizes, key=lambda s: s[2] - s[1])
    print('largest growth: entry %d, %d -> %d bytes' % big)


if __name__ == '__main__':
    main()
