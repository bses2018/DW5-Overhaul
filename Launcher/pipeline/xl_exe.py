"""Reads string tables out of the US Xtreme Legends program file on the player's own disc."""
import functools
import struct
from dw5fmt import *

OVERLAY = 0x619000


@functools.lru_cache(None)
def _file(name):
    lba, size = iso_files(XL_ISO)[name]
    with open(XL_ISO, 'rb') as f:
        f.seek(lba * SECTOR)
        return f.read(size)


@functools.lru_cache(None)
def _segments(overlay):
    d = _file('SLUS_212.99')
    at, n = u32(d, 28)[0], struct.unpack_from('<H', d, 44)[0]
    out = []
    for i in range(n):
        kind, off, va, _, size, _ = u32(d, at + 32 * i, 6)
        if kind == 1:
            out.append((va, d[off:off + size]))
    if overlay:
        out.insert(0, (OVERLAY, _file(overlay)))
    return out


def raw(va, n, overlay=None):
    for a, b in _segments(overlay):
        if a <= va < a + len(b):
            return b[va - a:va - a + n]
    raise ValueError('no data at %x' % va)


def string(va, overlay=None):
    b = raw(va, 4096, overlay)
    return b[:b.index(b'\0')].decode('latin1')


def table(va, n, stride=4, overlay=None):
    return [string(u32(raw(va + stride * i, 4, overlay), 0)[0], overlay) for i in range(n)]


def names(): return table(0x332cc0, 331)
def battles(): return table(0x333af0, 73)
def forces(): return table(0x333f20, 33)
