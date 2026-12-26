"""The created officers' profiles beside the health bar (archive entry 2151 = 0x867).

The entry holds 200 faces (sex, face, hair) and then 200 profiles. The PC release enlarged the faces from the disc's 48x64 to
72x96, each in a 128x128 picture of 9 sectors, and its code takes the profiles for the same: `0x5A387C` reads 9 sectors at
0x708 + 9 * n, and the health bar draws 72x96 of 128x128. But the profiles were left at 48x64 in 64x64 pictures of 3 sectors, and
half see-through (the console's 128, which means opaque, was not converted). So a battle shows a wrong, cut and pale picture, from
officer 67 on even a piece of the weapon pictures that follow in the archive.

This writes the entry as the code wants it: the faces as they are, the profiles from the US disc, 1.5 times larger, opaque.
-> build/entries_tex/2151.bin"""
import os
import struct
import numpy as np
from PIL import Image
from dw5fmt import GAME, SECTOR, pc_archive, xl_archive
from textures import dxt5, enlarge, tim2

ENTRY, DISC = 0x867, 26
COUNT, PC_SECTORS, DISC_SECTORS = 200, 9, 3
OUT = os.path.join(os.environ['DW5_OUT'], 'entries_tex', '%04d.bin' % ENTRY)


def body_at(g):
    """Where the picture of a GT1G file with one texture starts, and its size and format."""
    table = struct.unpack_from('<I', g, 12)[0]
    at = table + struct.unpack_from('<I', g, table)[0]
    return at + 8, 1 << (g[at + 2] & 15), 1 << (g[at + 2] >> 4), g[at + 1]


def image(g):
    o, w, h, kind = body_at(g)
    assert kind == 8, kind
    return Image.frombytes('RGBA', (w, h), bytes(g[o:o + w * h]), 'bcn', 3)


def profile(tim, face):
    """A profile of the disc in the file of a face."""
    im = tim2(tim)
    assert im.size == (48, 64), im.size
    sheet = Image.new('RGBA', (128, 128))
    sheet.paste(enlarge(im), (0, 0))
    a = np.asarray(sheet).reshape(32, 4, 32, 4, 4).swapaxes(1, 2).reshape(-1, 16, 4)
    o, w, h, kind = body_at(face)
    assert (w, h, kind) == (128, 128, 8)
    seen = a[..., 3].any(1)                         # what is not to be seen stays empty
    blocks = np.zeros((len(a), 16), np.uint8)
    blocks[seen] = dxt5(a[seen])
    return (face[:o] + blocks.tobytes() + face[o + w * h:]).ljust(PC_SECTORS * SECTOR, b'\0')


def build():
    pc, disc = pc_archive().read(ENTRY), xl_archive().read(DISC)
    assert len(pc) == COUNT * 12 * SECTOR and len(disc) == COUNT * 2 * DISC_SECTORS * SECTOR
    size, small = PC_SECTORS * SECTOR, DISC_SECTORS * SECTOR
    faces = pc[:COUNT * size]
    out = [faces]
    for n in range(COUNT):
        out.append(profile(disc[(COUNT + n) * small:(COUNT + n + 1) * small], faces[n * size:(n + 1) * size]))
    out = b''.join(out)
    assert len(out) == COUNT * 2 * size and out[:len(faces)] == faces
    return out, pc, disc


def check(out, pc, disc):
    """Every place the game reads holds the right person: compared with the disc's face and with the PC's own small profile."""
    size, small = PC_SECTORS * SECTOR, DISC_SECTORS * SECTOR
    flat = lambda im, to: np.asarray(im.resize(to, Image.BOX).convert('RGBA'), np.float32)
    ours, theirs = [], []
    for n in range(COUNT):
        big = image(out[(0x708 + 9 * n) * SECTOR:][:size])      # as the code at 5A387C reads it
        assert big.size == (128, 128) and big.crop((72, 0, 128, 128)).getextrema()[3][1] == 0
        assert big.getextrema()[3][1] >= 250, n                 # opaque
        ours.append(flat(big.crop((0, 0, 72, 96)), (24, 32)))
        g = pc[COUNT * size + n * small:][:small]
        t = np.array(image(g).crop((0, 0, 48, 64)))
        t[..., 3] = np.minimum(t[..., 3].astype(int) * 255 // 128, 255)
        theirs.append(flat(Image.fromarray(t, 'RGBA'), (24, 32)))
    a, b = (np.stack([x[..., :3] * x[..., 3:] / 255 for x in v]).reshape(COUNT, -1) for v in (ours, theirs))
    d = np.stack([np.abs(a[i] - b).mean(1) for i in range(COUNT)])
    assert (d.argmin(1) == np.arange(COUNT)).all(), 'a profile is not the person it should be'
    print('%d profiles, each closest to its own of the release: mean difference %.2f, next closest at least %.2f'
          % (COUNT, d.diagonal().mean(), (d + np.eye(COUNT) * 1e9).min()))


if __name__ == '__main__':
    out, pc, disc = build()
    check(out, pc, disc)
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    open(OUT, 'wb').write(out)
    print(OUT, len(out))
