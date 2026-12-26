"""Builds dw5english.dat, the English for the program's own strings, from the player's US
Xtreme Legends disc (exe_cells.tsv says which string goes where) and exe_english.tsv.

dw5english.dat: 'DW5E', version, count, then per pointer: its address, the string address it
must hold, CRC-32 of that string, offset of the English in the text that follows. Then the
lines of the data files that the DLL recognises when they are drawn (scene dialogue, and the
pages shown before a battle): CRC-32 of the Chinese, voice number, offset. Then the lists of words
that the PC program lost with Destiny and Edit Mode: list << 16 | index, offset."""
import functools
import hashlib
import os
import re
import collections
import struct
import sys
import zlib
import xl_exe
from PIL import ImageFont
from dw5fmt import *

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(os.environ['DW5_OUT'], 'dw5english.dat')
FMT = re.compile(r'%[-0-9.]*[a-zA-Z%]')
CONTROL = re.compile(r'\x1b(?:[CIM].|.)')
FONT = ImageFont.truetype('seguisb.ttf', 200)  # Segoe UI Semibold, the DLL's font
CELL = 24 / 20 * 200  # a Chinese character is 24 units wide, the English font 20 high


def width(s):
    """Width in half characters of the game's font."""
    return FONT.getlength(CONTROL.sub('', FMT.sub('Xiahou Dun', s))) / CELL * 2


def wrap(s, limit):
    out = []
    for line in s.split('\n'):
        cur = ''
        for w in line.split(' '):
            t = cur + ' ' + w if cur else w
            if cur and width(t) > limit:
                out.append(cur)
                t = w
            cur = t
        out.append(cur)
    return '\n'.join(out)


@functools.lru_cache(None)
def disc_lines(name):
    """SHA-1 -> every string of a program file on the disc, on one line."""
    lines = (re.sub(' +', ' ', s.replace(b'\n', b' ').decode('latin1')).strip() for s in xl_exe._file(name).split(b'\0'))
    return {hashlib.sha1(s.encode('latin1')).hexdigest()[:12]: s for s in lines}


def disc_line(name, sha):
    assert sha in disc_lines(name), 'not on the disc: ' + sha
    return disc_lines(name)[sha]


# --- lines of the data files ------------------------------------------------------
SCENES = range(1920, 2015), range(2205, 2296)  # PC archive, US archive
PAGES = (2158, 33), (2168, 63)  # before a battle; Legend Mode's opening texts
# One copy of the same table per officer: talks before a battle in Musou Mode; lives of the officers.
SLOTS = (2165, 57, 63, 617), (2167, 59, 48, 294)  # PC entry, US entry, officers, lines
VOICED = re.compile(rb'@(\d{4})\0')
SHOUT = {'哼！喝！喝啊！': 'Hmph! Hah! Hraaah!'}  # not on the US disc


def scene_lines(archive, ids):
    out = {}
    for i in ids:
        try:
            b = archive.read(i)
        except (IndexError, AssertionError):
            continue
        b = unpack(b) if b[:4] == b'LZP2' else b
        found = [(b[b.rfind(b'\0', 0, m.start()) + 1:m.start()], int(m[1])) for m in VOICED.finditer(b)]
        if found:
            out[i] = found
    return out


def mesc_strings(b):
    b = unpack(b) if b[:4] == b'LZP2' else b
    return mesc_read(b[b.index(b'MESC'):])


# Bodyguards are named from two tables of 128 words, and the game keeps the result in the save, in
# 9 bytes: too few for English. So the tables stay Chinese and every pair is known to the DLL.
GUARD_NAMES = range(0x663E78, 0x664278, 4)  # 128 surnames, 128 given names
# Where the US table has another word than the Chinese one.
PINYIN = {'王': 'Wang', '夏侯': 'Xiahou', '太史': 'Taishi', '龐': 'Pang', '公孫': 'Gongsun', '皇甫': 'Huangfu', '莊': 'Zhuang',
          '柏': 'Bai', '萬': 'Wan', '辟': 'Bi', '萱': 'Xuan'}


def exe_words(cells):
    """The strings that these pointers of the untouched program lead to (.rdata is readable on disk)."""
    b = open(os.path.join(GAME, 'Shin Sangokumusou 4 Special.exe'), 'rb').read()
    pe = u32(b, 0x3C)[0]
    n, opt = struct.unpack_from('<H', b, pe + 6)[0], struct.unpack_from('<H', b, pe + 20)[0]
    sections = [struct.unpack_from('<8s4I', b, pe + 24 + opt + 40 * i) for i in range(n)]

    def at(va):
        for _, size, rva, raw, offset in sections:
            if rva <= va - 0x400000 < rva + raw:
                return offset + va - 0x400000 - rva
        raise ValueError(hex(va))
    return [cstr(b, at(u32(b, at(c))[0])) for c in cells]


def guard_names(english):
    """(Chinese, None) -> English for every name the game can make up."""
    words = []
    for cell, zh in zip(GUARD_NAMES, exe_words(GUARD_NAMES)):
        words.append((zh, PINYIN.get(zh.decode('cp950'), english[cell].strip())))
    return {(a + c, None): b + ' ' + d for a, b in words[:128] for c, d in words[128:]}


def phrases():
    """(Chinese, voice or None) -> English. The same scene has the same voice numbers in both games."""
    pc, xl = pc_archive(), xl_archive()
    zh, en = scene_lines(pc, SCENES[0]), scene_lines(xl, SCENES[1])
    voices = lambda lines: tuple(n for _, n in lines)
    us = {}
    for v in en.values():
        us.setdefault(voices(v), v)
    seen = collections.defaultdict(collections.Counter)
    for i, v in zh.items():
        for (z, n), (e, _) in zip(v, us[voices(v)]):
            if any(c > 0x80 for c in z):
                seen[z][e.decode('latin1').strip(), n] += 1
    out = {}
    for z, c in seen.items():
        if z.decode('cp950', 'replace') in SHOUT:
            out[z, None] = SHOUT[z.decode('cp950', 'replace')]
            continue
        usable = {k: v for k, v in c.items() if k[0] and k[0].isascii()}
        if not usable:
            continue
        total = collections.Counter()
        for (e, _), v in usable.items():
            total[e] += v
        out[z, None] = best = total.most_common(1)[0][0]
        for e, n in usable:
            if e != best and n != 9999:
                out[z, n] = e
    for one, other in PAGES:
        a, b = mesc_strings(pc.read(one)), mesc_strings(xl.read(other))
        assert len(a) == len(b), (one, len(a), len(b))
        for z, e in zip(a, b):
            if any(c > 0x80 for c in z) and len(z) > 4:
                out[z, None] = ' '.join(e.decode('ascii').split())
    for one, other, officers, count in SLOTS:
        a, b = ([mesc_strings(x) for x in unpack_slots(f.read(i))] for f, i in ((pc, one), (xl, other)))
        assert len(a) == len(b) == officers, (one, len(a), len(b))
        assert all(x == a[0] for x in a) and all(x == b[0] for x in b), (one, 'the officers have different tables')
        assert len(a[0]) == len(b[0]) == count, (one, len(a[0]), len(b[0]))
        for z, e in zip(a[0], b[0]):
            if any(c > 0x80 for c in z):  # six lines stand there twice with other words in English: the first
                out.setdefault((z, None), ' '.join(e.decode('ascii').split()))
    return out


# Lists of words of Destiny and Edit Mode (strings.h: Words): address on the disc, how many.
LISTS = [(0x336B70, 9), (0x336A50, 26), (0x336910, 4), (0x3368D0, 9), (0x336CC0, 20), (0x337190, 20)]
QUESTIONS = ('OVL_01.BIN', '9e601fd9355e'),  # a window whose text the release left empty (45D012)
ENDINGS = 0x63EE70, 55, 7  # in OVL_02: which names stand in each text of the ending; 255 = no more


def lost_words():
    out = {(k, i): s for k, (va, n) in enumerate(LISTS) for i, s in enumerate(xl_exe.table(va, n))}
    va, n, wide = ENDINGS
    for i in range(n):
        row = xl_exe.raw(va + i * wide, wide, 'OVL_02.BIN')
        kinds = row.rstrip(b'\xff')
        assert all(k < 9 for k in kinds), (i, row)
        out[len(LISTS), i] = ''.join(map(str, kinds))
    for i, line in enumerate(QUESTIONS):
        out[len(LISTS) + 1, i] = disc_line(*line).replace('. ', '.\n')
    return out


def main():
    own = {}
    for line in open(os.path.join(HERE, 'exe_english.tsv'), encoding='utf-8'):
        if line[0] == '#' or not line.strip():
            continue
        key, text = line.rstrip('\n').split('\t')
        assert key not in own, key
        own[key] = text
    rows, used, notes, guards = [], set(), [], {}
    for line in open(os.path.join(HERE, 'exe_cells.tsv'), encoding='ascii'):
        if line[0] == '#':
            continue
        cell, va, crc, wide, lines, kind, source = line.rstrip('\n').split('\t')
        wide, lines = int(wide), int(lines)
        key = 'cell:' + cell if 'cell:' + cell in own else va if source == 'own' else None
        if key:
            used.add(key)
            text = own[key]
            if text[0] == '@':
                text = disc_line(*text[1:].split('#', 1))
            text = text.replace('\\n', '\n').replace('~', '\x1b')
            if va < '65d000' or va >= '660000':  # a message in a window (movie lines wrap by themselves)
                if width(max(text.split('\n'), key=width)) > max(wide * 1.05, 30):
                    text = wrap(text, max(wide * 1.05, 30))
                if text.count('\n') + 1 > max(lines, 1) + 2:
                    notes.append('%s: %d lines for %d: %r' % (va, text.count('\n') + 1, lines, text))
        else:
            name, at, *suffix = source.split(':')
            overlay = None if name == 'SLUS_212.99' else name
            at = int(at, 16)
            text = xl_exe.string(struct.unpack('<I', xl_exe.raw(at, 4, overlay))[0], overlay)
            text = text.replace('\n', ' ') if FMT.search(text) else text
            text += ''.join(suffix)
            if not text.strip():
                notes.append('%s: empty on the disc' % cell)
                continue
        assert all(c in '\n\x1b' or ' ' <= c <= '~' for c in text), (va, text)
        assert len(text) < 250, (va, len(text), text)
        if int(cell, 16) in GUARD_NAMES:
            guards[int(cell, 16)] = text
            continue
        rows.append((int(cell, 16), int(va, 16), int(crc, 16), text, kind))
    left = set(own) - used
    assert not left, ('translations without a pointer', sorted(left)[:20])
    pool, where = bytearray(b'\0'), {}
    for *_, text, kind in rows:
        if text not in where:
            where[text] = len(pool)
            pool += text.encode('ascii') + b'\0'
            pool += b'\0' * max(0, 64 - len(text))  # one string is copied by a fixed size
    lines = []
    for (z, voice), text in {**guard_names(guards), **phrases()}.items():
        if text not in where:
            where[text] = len(pool)
            pool += text.encode('ascii') + b'\0'
        lines.append((zlib.crc32(z), 0xFFFFFFFF if voice is None else voice, where[text]))
    lost = []
    for (k, i), text in sorted(lost_words().items()):
        if text and text not in where:
            where[text] = len(pool)
            pool += text.encode('ascii') + b'\0'
        lost.append((k << 16 | i, where[text] if text else 0))
    lines.sort()
    assert len({x[:2] for x in lines}) == len(lines), 'two lines with the same CRC-32'
    head = struct.pack('<4sIIIII', b'DW5E', 3, len(rows), len(pool), len(lines), len(lost))
    body = b''.join(struct.pack('<4I', c, v, crc, where[t]) for c, v, crc, t, _ in rows)
    body += b''.join(struct.pack('<3I', *x) for x in lines)
    body += b''.join(struct.pack('<2I', *x) for x in lost)
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    open(OUT, 'wb').write(head + body + pool)
    if '--list' in sys.argv:
        for c, v, _, t, k in rows:
            print('%x %x %s %r' % (c, v, k, t))
    for n in notes:
        print('note', n)
    print('dw5english.dat: %d pointers, %d lines of the data files, %d words of the lost modes, %d different strings, %d bytes' % (len(rows), len(lines), len(lost), len(where), len(head) + len(body) + len(pool)))


main()
