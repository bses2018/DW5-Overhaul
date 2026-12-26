"""Brings a save of Dynasty Warriors 5 Xtreme Legends (PlayStation 2, US) into the save of the PC game.

    ps2save.py CARD_OR_SAVE [--pc save.dat] [--out new.dat] [--destiny] [--install]

CARD_OR_SAVE is a memory card image (.ps2), an exported save (.psu) or the save file BASLUS-21299 itself; it is only read.
Without --install the result is written to --out (default: save_from_ps2.dat in the current folder). With --install the PC save
is copied to a backup beside it first and then replaced.

The Xtreme Legends save is enough: what it had taken over from a Dynasty Warriors 5 save (the game offers that when it makes
its own) is part of it. Nothing the PC save has gets lost or worse: records keep the better value, an officer keeps the
version with more KOs, and officers, bodyguards and Musou Mode games go into free places.

Both games come from the same source; the sections were paired through the functions that read them (PC 4E39A0-4E3B40,
US disc 1ABC50-1ABE20). They are equal but for the length of names, the list of music and the number of Musou Mode games."""
import argparse
import datetime
import json
import os
import shutil
import struct
import subprocess
import sys

import xl_exe
from dw5fmt import GAME

XL_SIZE, PC_SIZE = 0x8820, 0xB3B0
FOLDER = 'BASLUS-21299'
OFFICERS, STAGES, GUARDS, RUNS_XL, RUNS_PC, EDITS = 48, 87, 8, 16, 100, 10
NONE = 0x3B          # no officer
NO_GUARD = 8
FREE_RUN = 0x30
EMPTY_WEAPON = 228
DESTINY = 10         # the officer of Destiny Mode sits behind the created ones

# section: (offset in the US save, size of a record there, offset on PC, size there, records)
AT = {'counts': (0xD0, 12, 0xE0, 12, 1), 'officers': (0xDC, 0x58, 0xEC, 0x58, OFFICERS), 'items': (0x1524, 0x28, 0x1534, 0x28, 1),
      'stages': (0x154C, 12, 0x155C, 12, STAGES), 'guards': (0x1960, 0x2C, 0x1970, 0x24, GUARDS),
      'musou': (0x1AC0, 16, 0x1A90, 16, OFFICERS), 'challenge': (0x1DC0, 0x12C, 0x1D90, 0x12C, 1),
      'runs': (0x1EEC, 0x70, 0x1EBC, 0x70, RUNS_XL), 'edits': (0x25EC, 0x78, 0x4A7C, 0x70, EDITS + 1),
      'destiny': (0x2B14, 0x1DC, 0x4F4C, 0x1DC, 1), 'destiny2': (0x2CF0, 0x788, 0x5128, 0x6E8, 1)}
MUSIC_XL, MUSIC_PC, MOVIES_XL, MOVIES_PC, MOVIES = 0x90, 0x98, 0x9C, 0xA4, 73
# Which track each bit stands for: 330CC0 on the US disc, 65D040 on PC. The films have the same order in both.
_SAME = [0, 1, 2, 10, 3, 4, 5, 6, 11, 7, 8, 9, *range(12, 27), 44, *range(28, 40), 46]
TRACKS_XL = _SAME + [73, 52, 53, 48, 49, 51, *range(55, 73), 40, 54, 50, 41, 47, 42, 43, 45]
TRACKS_PC = _SAME + [48, 49, *range(55, 73), 40, 50, 41, 42, 43, 45]


class SaveError(Exception):
    pass


def xl_at(name, i=0):
    a, n = AT[name][:2]
    return slice(a + n * i, a + n * i + n)


def pc_at(name, i=0):
    a, n = AT[name][2:4]
    return slice(a + n * i, a + n * i + n)


# --- names -----------------------------------------------------------------------------------------------------------------

class Exe:
    """The constants (.rdata) of the untouched PC program; they are readable on disk."""

    def __init__(self):
        with open(os.path.join(GAME, 'Shin Sangokumusou 4 Special.exe'), 'rb') as h:
            self.b = b = h.read()
        pe = struct.unpack_from('<I', b, 0x3C)[0]
        n, opt = struct.unpack_from('<H', b, pe + 6)[0], struct.unpack_from('<H', b, pe + 20)[0]
        self.sections = [struct.unpack_from('<8s4I', b, pe + 24 + opt + 40 * i) for i in range(n)]

    def raw(self, va, n):
        for _, _, rva, size, off in self.sections:
            if rva <= va - 0x400000 < rva + size:
                return self.b[off + va - 0x400000 - rva:][:n]
        raise SaveError('unknown version of the PC game')

    def words(self, table, n):
        for p in struct.unpack('<%dI' % n, self.raw(table, 4 * n)):
            yield self.raw(p, 64).split(b'\0')[0]


class Names:
    """The PC game keeps names in 9 bytes, Chinese for its own ones; the English patch turns those into English on screen."""

    def __init__(self):
        exe = Exe()
        english = [xl_exe.string(p).strip() for p in struct.unpack('<256I', xl_exe.raw(0x335CD0, 512) + xl_exe.raw(0x336070, 512))]
        chinese = list(exe.words(0x663E78, 256))  # 128 surnames, 128 given names
        self.guards, self.english = {}, {}
        # the four bodyguards of a new game: several Chinese names can have the same English one
        self.first = [exe.raw(0x65BEC0 + 0x24 * k, 0x24) for k in range(4)]
        for k, r in enumerate(self.first):
            self.guards[ascii_name(xl_exe.raw(0x3374A0 + 0x2C * k, 0x2C)[1:0x11])] = r[1:10].split(b'\0')[0]
        for a, x in zip(english[:128], chinese[:128]):
            for b, y in zip(english[128:], chinese[128:]):
                self.guards.setdefault(a + ' ' + b, x + y)
                self.english[x + y] = a + ' ' + b
        for k, r in enumerate(self.first):
            self.english[r[1:10].split(b'\0')[0]] = ascii_name(xl_exe.raw(0x3374A0 + 0x2C * k, 0x2C)[1:0x11])
        self.officers = list(exe.words(0x663088, OFFICERS))
        with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'officer_names.json'), encoding='utf-8') as h:
            shown = json.load(h)
        self.shown = [shown.get(n.decode('cp950'), 'officer %d' % i) for i, n in enumerate(self.officers)]

    def guard(self, name):
        return self.guards.get(name)

    def seen(self, r):
        """A bodyguard as the player sees them: several Chinese names have the same English one."""
        n = r[1:10].split(b'\0')[0]
        return self.english.get(n) or n.decode('ascii', 'replace'), r[10:]


def ascii_name(b):
    return b.split(b'\0')[0].decode('ascii', 'replace').strip()


def short(name, notes, kind):
    if len(name) > 8:
        notes.append('%s "%s" is called "%s" on PC, which has room for 8 letters' % (kind, name, name[:8].rstrip()))
    return name[:8].rstrip().encode('ascii', 'replace')


# --- records whose name is shorter on PC -----------------------------------------------------------------------------------

def guard_to_pc(r, names, notes):
    if not r[0]:
        return bytes(0x24)
    name = ascii_name(r[1:0x11])
    b = names.guard(name) or short(name, notes, 'The bodyguard')
    return r[:1] + b.ljust(9, b'\0') + r[0x11:0x1B] + r[0x1C:0x2C]


def edit_to_pc(r, notes):
    if not r[0]:
        return bytes(0x70)
    return r[:0x58] + short(ascii_name(r[0x58:0x68]), notes, 'The officer').ljust(9, b'\0') + r[0x68:0x76] + bytes(1)


def ranks_to_pc(r, names):
    """Destiny Mode's list of ten: officer, rank, a flag, name, two numbers."""
    out = b''
    for i in range(0, 0xF0, 0x18):
        who, rank, flag, name = r[i], r[i + 1], r[i + 2], ascii_name(r[i + 4:i + 0x14])
        b = names.officers[who] if who < OFFICERS else name[:8].encode('ascii', 'replace')
        out += bytes([who, rank & 0x3F | (flag & 3) << 6]) + b[:9].ljust(10, b'\0') + r[i + 0x14:i + 0x18]
    return out


def destiny2_to_pc(r, names, notes):
    out = r[:0x180] + ranks_to_pc(r[0x180:0x270], names) + r[0x270:0x2D8]
    return out + b''.join(edit_to_pc(r[0x2D8 + 0x78 * i:0x2D8 + 0x78 * i + 0x78], notes) for i in range(EDITS))


def convert(x, names):
    """The US save in the PC layout: {section: [records]}, music and film bits, and remarks."""
    if len(x) != XL_SIZE or sum(x[4:]) & 0xFFFFFFFF != struct.unpack_from('<I', x)[0]:
        raise SaveError('this is not an intact save of Xtreme Legends (US)')
    notes, out = [], {}
    for name, (_, _, _, size, count) in AT.items():
        rows = [bytes(x[xl_at(name, i)]) for i in range(count)]
        if name == 'guards':
            rows = [guard_to_pc(r, names, notes) for r in rows]
        elif name == 'edits':
            rows = [edit_to_pc(r, notes) for r in rows]
        elif name == 'destiny2':
            rows = [destiny2_to_pc(r, names, []) for r in rows]
        assert all(len(r) == size for r in rows), name
        out[name] = rows
    bits = int.from_bytes(x[MUSIC_XL:MUSIC_XL + 12], 'little')
    heard = {t for i, t in enumerate(TRACKS_XL) if bits >> i & 1}
    music = sum(1 << i for i, t in enumerate(TRACKS_PC) if t in heard)
    return out, music, int.from_bytes(x[MOVIES_XL:MOVIES_XL + 12], 'little') & (1 << MOVIES) - 1, notes


# --- merging ---------------------------------------------------------------------------------------------------------------

def best_officer(a, b):
    """a = PC, b = PS2. The version with more KOs, with the other one's weapons in its free places."""
    u = lambda r: struct.unpack_from('<I', r, 0x54)[0]
    win, other = (b, a) if u(b) > u(a) else (a, b)
    win = bytearray(win)
    win[0] = a[0] | b[0]
    lost = []
    if u(other):
        slots = lambda r: [bytes(r[0x14 + 16 * i:0x24 + 16 * i]) for i in range(4)]
        kind = lambda s: struct.unpack_from('<H', s)[0]
        for s in slots(other):
            mine = slots(win)
            if kind(s) == EMPTY_WEAPON or kind(s) in map(kind, mine):
                continue
            free = [i for i in range(4) if kind(mine[i]) == EMPTY_WEAPON]
            if free:
                win[0x14 + 16 * free[0]:0x24 + 16 * free[0]] = s
            else:
                lost.append(kind(s))
    return bytes(win), u(b) > u(a), lost


def best_challenge(a, b, who):
    """Six lists of ten: officers (6 x 10 bytes), then results (6 x 10 numbers). The first list is of times."""
    ids, values = b'', b''
    for k in range(6):
        rows = []
        for r, name in ((a, lambda n: n), (b, who)):
            for i in range(10):
                row = (struct.unpack_from('<I', r, 60 + 40 * k + 4 * i)[0], name(r[10 * k + i]))
                if row[1] is not None and row not in rows:
                    rows.append(row)
        rows = sorted(rows, key=lambda t: t[0] if k == 0 else -t[0])[:10]
        ids += bytes(t[1] for t in rows)
        values += struct.pack('<10I', *(t[0] for t in rows))
    return ids + values


def merge(pc, x, names, destiny=False):
    """The PC save with everything of the US save x that it does not have or has worse. Returns it and a report."""
    if len(pc) != PC_SIZE:
        raise SaveError('the PC save has an unexpected size')
    new, music, movies, notes = convert(x, names)
    out, say = bytearray(pc), []
    old = lambda name, i=0: bytes(pc[pc_at(name, i)])

    def put(name, i, r):
        out[pc_at(name, i)] = r

    # created officers and bodyguards first: other records name them by their place
    # a bodyguard of a new game who has done nothing yet, and goes with nobody, may give way
    busy = {old('runs', i)[k] for i in range(RUNS_PC) for k in (0x6D, 0x6F) if old('runs', i)[0] != FREE_RUN}
    idle = [i for i in range(GUARDS) if old('guards', i) in names.first and i not in busy]

    def place(name, places, rows, skip, what, same_as, called, spare=()):
        where, used = {}, {i for i in range(places) if old(name, i)[0]}
        for i, r in rows:
            same = [k for k in range(places) if same_as(bytes(out[pc_at(name, k)])) == same_as(r)]
            free = [k for k in range(places) if k not in used] or [k for k in spare if k in used and k not in where.values()]
            if same:
                where[i] = same[0]
            elif r in skip:
                pass
            elif free:
                where[i] = free[0]
                used.add(free[0])
                put(name, free[0], r)
                say.append('%s %s added' % (what, called(r)))
            else:
                notes.append('%s %s left out: all %d places on PC are taken' % (what, called(r), places))
        return where

    edits = place('edits', EDITS, [(i, r) for i, r in enumerate(new['edits'][:EDITS]) if r[0]], (), 'created officer', bytes,
                  lambda r: ascii_name(r[0x58:0x61]))
    guards = place('guards', GUARDS, [(i, r) for i, r in enumerate(new['guards']) if r[0]], names.first, 'bodyguard', names.seen,
                   lambda r: names.seen(r)[0], idle)

    def who(n):
        return n if n < 0x30 or n >= 0x30 + EDITS else 0x30 + edits[n - 0x30] if n - 0x30 in edits else None

    for i in range(OFFICERS):
        r, better, lost = best_officer(old('officers', i), new['officers'][i])
        put('officers', i, r)
        if better:
            say.append('%s brought over (%d KOs)' % (names.shown[i], struct.unpack_from('<I', r, 0x54)[0]))
        elif r != old('officers', i):
            say.append('%s: weapons added' % names.shown[i])
        if lost:
            notes.append('%s has no free place for %d weapon(s) of the other save' % (names.shown[i], len(lost)))

    for i in range(STAGES):
        a, b = (struct.unpack('<BBHHHI', r) for r in (old('stages', i), new['stages'][i]))
        r = (a[0] | b[0], a[1] | b[1], *map(max, a[2:5], b[2:5]), min(a[5], b[5]))
        put('stages', i, struct.pack('<BBHHHI', *r))
        if r != a:
            say.append('stage record')
    for i in range(OFFICERS):
        a, b = (struct.unpack('<HHIII', r) for r in (old('musou', i), new['musou'][i]))
        r = (*map(max, a[:4], b[:4]), min(a[4], b[4]))
        put('musou', i, struct.pack('<HHIII', *r))
        if r != a:
            say.append('Musou Mode record')

    a, b = old('items'), new['items'][0]
    r = bytes((max((v for v in p if v != 0xFF), default=0xFF)) for p in zip(a, b))
    put('items', 0, r)
    say += ['item'] * sum(p != q for p, q in zip(a, r))
    a, b = old('counts'), new['counts'][0]
    put('counts', 0, bytes(map(max, a[:6], b[:6])) + bytes(p | q for p, q in zip(a[6:], b[6:])))
    put('challenge', 0, best_challenge(old('challenge'), new['challenge'][0], who))
    if bytes(out[pc_at('challenge')]) != old('challenge'):
        say.append('Challenge Mode ranking')

    for at, bits, what in ((MUSIC_PC, music, 'track of music'), (MOVIES_PC, movies, 'film')):
        a = int.from_bytes(pc[at:at + 12], 'little')
        out[at:at + 12] = (a | bits).to_bytes(12, 'little')
        say += [what] * bin(bits & ~a).count('1')

    # Musou Mode games that are under way
    bare = lambda r: r[:0x6C]
    have = {bare(old('runs', i)) for i in range(RUNS_PC)}
    free = [i for i in range(RUNS_PC) if old('runs', i)[0] == FREE_RUN]
    for r in new['runs']:
        if r[0] == FREE_RUN or bare(r) in have:
            continue
        r = bytearray(r)
        for k in (0x6D, 0x6F):  # the bodyguard who comes along
            r[k] = guards.get(r[k], NO_GUARD)
        for k in (0x6C, 0x6E):
            r[k] = who(r[k]) if who(r[k]) is not None else NONE
        if free:
            put('runs', free.pop(0), bytes(r))
            say.append('Musou Mode game under way')
        else:
            notes.append('a Musou Mode game left out: no free place')

    if new['edits'][DESTINY][0]:
        if destiny or not old('edits', DESTINY)[0]:
            put('edits', DESTINY, new['edits'][DESTINY])
            put('destiny', 0, new['destiny'][0])
            put('destiny2', 0, new['destiny2'][0])
            say.append('Destiny Mode game')
        else:
            notes.append('the PC save has a Destiny Mode game of its own, which stays (--destiny takes the one from the PS2)')
    return bytes(out), say, notes


# --- files -----------------------------------------------------------------------------------------------------------------

def from_card(f):
    pl, pc = struct.unpack_from('<HH', f, 0x28)
    clusters, alloc, _, root = struct.unpack_from('<IIII', f, 0x30)
    ifc = struct.unpack_from('<32I', f, 0x50)
    raw, size = pl + (pl // 512 * 16 if len(f) > clusters * pc * pl else 0), pl * pc

    def cluster(n):
        if n >= clusters:
            raise SaveError('the memory card is damaged')
        return b''.join(f[(n * pc + i) * raw:(n * pc + i) * raw + pl] for i in range(pc))

    def chain(n):
        out, k = [], size // 4
        while len(out) <= clusters:
            out.append(cluster(alloc + n))
            table = struct.unpack_from('<I', cluster(ifc[n // k // k]), n // k % k * 4)[0]
            n = struct.unpack_from('<I', cluster(table), n % k * 4)[0]
            if not n & 0x80000000 or n == 0xFFFFFFFF:
                return b''.join(out)
            n &= 0x7FFFFFFF
        raise SaveError('the memory card is damaged')

    def entries(d, count):
        for i in range(count):
            mode, _, length = struct.unpack_from('<HHI', d, i * 512)
            if mode & 0x8000:
                yield d[i * 512 + 64:i * 512 + 96].split(b'\0')[0].decode('latin1'), length, struct.unpack_from('<I', d, i * 512 + 16)[0]
    top = chain(root)
    for name, length, at in entries(top, struct.unpack_from('<I', top, 4)[0]):
        if name == FOLDER:
            for n, size_, at_ in entries(chain(at), length):
                if n == FOLDER:
                    return chain(at_)[:size_]
    raise SaveError('there is no save of Xtreme Legends (US) on this memory card')


def from_psu(f):
    count, at = struct.unpack_from('<I', f, 4)[0], 512
    for _ in range(count):
        mode, _, length = struct.unpack_from('<HHI', f, at)
        name = f[at + 64:at + 96].split(b'\0')[0].decode('latin1')
        at += 512
        if mode & 0x10:
            if name == FOLDER:
                return f[at:at + length]
            at += (length + 1023) // 1024 * 1024
    raise SaveError('this file holds no save of Xtreme Legends (US)')


def read_source(path):
    with open(path, 'rb') as h:
        f = h.read()
    if f[:28] == b'Sony PS2 Memory Card Format ':
        return from_card(f)
    if len(f) == XL_SIZE:
        return f
    if len(f) > 1536 and struct.unpack_from('<H', f)[0] & 0xF030 == 0x8020:
        return from_psu(f)
    raise SaveError('this is neither a formatted memory card nor a save of Xtreme Legends (US)')


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('source')
    p.add_argument('--pc', default=os.path.expanduser(r'~\Documents\KOEI\Shin Sangokumusou 4 Special\Savedata\save.dat'))
    p.add_argument('--out', default='save_from_ps2.dat')
    p.add_argument('--destiny', action='store_true', help='take the Destiny Mode game of the PS2 even if the PC save has one')
    p.add_argument('--install', action='store_true', help='replace the PC save, after a backup')
    a = p.parse_args()
    if not os.path.exists(a.pc):
        raise SaveError('there is no PC save yet: start the game once and save')
    pc = open(a.pc, 'rb').read()
    out, say, notes = merge(pc, read_source(a.source), Names(), a.destiny)
    for s in dict.fromkeys(say):
        print('%4d x %s' % (say.count(s), s))
    if not say:
        print('The PC save already has everything.')
    for s in notes:
        print('Note:', s)
    if a.install:
        if 'Shin Sangokumusou 4 Speci' in subprocess.run(['tasklist'], capture_output=True, text=True, errors='replace').stdout:
            raise SaveError('close the game first')
        backup = a.pc + datetime.datetime.now().strftime('.before_ps2_%Y-%m-%d_%H%M%S')
        shutil.copy2(a.pc, backup)
        a.out = a.pc
        print('The old save is kept as', backup)
    with open(a.out, 'wb') as h:
        h.write(out)
    print('Written:', a.out)


if __name__ == '__main__':
    sys.stdout.reconfigure(errors='replace')
    try:
        main()
    except SaveError as e:
        sys.exit('Error: %s' % e)
    except (struct.error, IndexError):
        sys.exit('Error: the file is damaged')
