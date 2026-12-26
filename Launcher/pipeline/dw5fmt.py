"""Readers and writers for the Dynasty Warriors 5 Special (PC, Taiwan) and
Dynasty Warriors 5 Xtreme Legends (PS2, US) data files. Nothing here writes to
the game folder."""
import ctypes, os, struct

HERE = os.path.dirname(os.path.abspath(__file__))
GAME = os.environ['DW5_GAME']
XL_ISO = os.environ['DW5_XL_ISO']
SECTOR = 2048
_lz = ctypes.CDLL(os.path.join(HERE, 'lzp2.dll'))


def u32(b, o, n=1):
    return struct.unpack_from('<%dI' % n, b, o)


def align(x, a):
    return (x + a - 1) & ~(a - 1)


def cstr(b, o):
    return b[o:b.index(b'\0', o)]


# --- archives ---------------------------------------------------------------
class Archive:
    """SM4L index + BIN. Entries: sector, sector count, byte size, 0."""

    def __init__(self, idx, bin_path, base=0):
        magic, n, self.total, _ = struct.unpack_from('<4sIII', idx)
        assert magic == b'SM4L'
        self.entries = [u32(idx, 16 + 16 * i, 4) for i in range(n)]
        self.path, self.base = bin_path, base

    def read(self, i):
        sec, _, size, _ = self.entries[i]
        with open(self.path, 'rb') as f:
            f.seek(self.base + sec * SECTOR)
            d = f.read(size)
        assert len(d) == size
        return d


def pc_archive(root=GAME):
    d = os.path.join(root, 'linkdata')
    return Archive(open(os.path.join(d, 'LINKDATA.IDX'), 'rb').read(), os.path.join(d, 'LINKDATA.BIN'))


def iso_files(path):
    """name -> (lba, size) for the root folder of an ISO9660 image."""
    out = {}
    with open(path, 'rb') as f:
        f.seek(16 * SECTOR)
        lba, _, size = struct.unpack_from('<III', f.read(SECTOR), 156 + 2)
        f.seek(lba * SECTOR)
        b = f.read(size)
    o = 0
    while o < size:
        if not b[o]:
            o = (o // SECTOR + 1) * SECTOR
            continue
        name = b[o + 33:o + 33 + b[o + 32]].split(b';')[0].decode('latin1')
        out[name] = (u32(b, o + 2)[0], u32(b, o + 10)[0])
        o += b[o]
    return out


def xl_archive(iso=XL_ISO):
    fs = iso_files(iso)
    if 'SLUS_212.99' not in fs:
        raise SystemExit('Not the US Dynasty Warriors 5 Xtreme Legends disc: ' + iso)
    with open(iso, 'rb') as f:
        f.seek(fs['LINKDATA.IDX'][0] * SECTOR)
        idx = f.read(fs['LINKDATA.IDX'][1])
    return Archive(idx, iso, fs['LINKDATA.BIN'][0] * SECTOR)


# --- LZP2 (this game: one block for the whole file, payload padded to 16) ----
LZ_VER = 0x3F8147AE


def unpack(b):
    if b[:4] != b'LZP2':
        return b
    size, z = u32(b, 8, 2)
    assert 16 + z == len(b), 'more than one LZP2 block'
    out = ctypes.create_string_buffer(size)
    assert _lz.lz_dec(b[16:], z, out, size) == size
    return out.raw


def unpack_slots(b):
    """An entry made of equally large slots, each with its own LZP2 block (one per officer)."""
    out = []
    for o in range(0, len(b), SECTOR):
        if b[o:o + 4] == b'LZP2' and u32(b, o + 4)[0] == LZ_VER:
            out.append(unpack(b[o:o + 16 + u32(b, o + 12)[0]]))
    return out


def pack(d, best=False):
    """best: slower, and one or two percent smaller."""
    cap = len(d) + len(d) // 32 + 64
    out = ctypes.create_string_buffer(cap)
    n = (_lz.lz_best if best else _lz.lz_enc)(d, len(d), out, cap)
    assert n > 0
    body = out.raw[:n].ljust(align(n, 16), b'\0')
    return struct.pack('<4sIII', b'LZP2', LZ_VER, len(d), len(body)) + body


# --- string tables -----------------------------------------------------------
def table_read(b, o=0):
    """u32 count, u32 offsets[count] (from the table start), strings."""
    n = u32(b, o)[0]
    return [cstr(b, o + x) for x in u32(b, o + 4, n)]


def table_write(ss):
    return _pool(ss, 4 + 4 * len(ss), struct.pack('<I', len(ss)))


def bare_read(b):
    """u32 offsets[], strings; the count is implied by the first offset."""
    return [cstr(b, x) for x in u32(b, 0, u32(b, 0)[0] // 4)]


def bare_write(ss):
    return _pool(ss, 4 * len(ss), b'')


def _pool(ss, pos, head):
    offs, body = [], b''.join(s + b'\0' for s in ss)
    for s in ss:
        offs.append(pos)
        pos += len(s) + 1
    return head + struct.pack('<%dI' % len(offs), *offs) + body


# MESC: magic, count, size, offsets (from the magic), strings
def mesc_read(b):
    assert b[:4] == b'MESC'
    return [cstr(b, x) for x in u32(b, 12, u32(b, 4)[0])]


def mesc_write(ss):
    body = _pool(ss, 12 + 4 * len(ss), b'')
    return struct.pack('<4sII', b'MESC', len(ss), 12 + len(body)) + body


# DICH / DICC: magic, count, size, 0; per record k offsets + record length.
# Field 0 is a short binary/reading field and is always kept.
DIC_FIELDS = {b'DICH': 3, b'DICC': 4}


def dic_read(b):
    k = DIC_FIELDS[b[:4]]
    n = u32(b, 4)[0]
    recs = []
    for i in range(n):
        w = u32(b, 16 + 4 * (k + 1) * i, k + 1)
        ends = list(w[1:k]) + [None]
        recs.append([b[w[j]:ends[j]] if ends[j] else cstr(b, w[j]) + b'\0' for j in range(k)])
    return recs


def dic_write(magic, recs):
    k = DIC_FIELDS[magic]
    pos = 16 + 4 * (k + 1) * len(recs)
    head, body = b'', b''
    for r in recs:
        o = []
        p = pos
        for f in r:
            o.append(p)
            p += len(f)
        d = b''.join(r)
        d = d.ljust(align(len(d), 4), b'\0')
        head += struct.pack('<%dI' % (k + 1), *o, len(d))
        body += d
        pos += len(d)
    return struct.pack('<4sIII', magic, len(recs), pos, 0) + head + body


# container: u32 n, u32 size/16 [n], padding to 16, parts
def box_read(b):
    n = u32(b, 0)[0]
    p = align(4 + 4 * n, 16)
    parts = []
    for s in u32(b, 4, n):
        parts.append(b[p:p + s * 16])
        p += s * 16
    assert p == len(b)
    return parts


def box_write(parts):
    parts = [x.ljust(align(len(x), 16), b'\0') for x in parts]
    h = struct.pack('<%dI' % (len(parts) + 1), len(parts), *[len(x) // 16 for x in parts])
    return h.ljust(align(len(h), 16), b'\0') + b''.join(parts)
