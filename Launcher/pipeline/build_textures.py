"""Puts English into the game's menu pictures.
Nearly all of it is the US disc's own art (disc_art.py). What is painted here has no counterpart on the
US discs. Reads the player's own archives (or the entry build_text.py made) and writes
build/entries_tex/NNNN.bin.
  python build_textures.py [entry ...] [--preview folder]"""
import os, sys, time
from concurrent.futures import ProcessPoolExecutor
from dw5fmt import *
from textures import *
from disc_art import ART
import disc_art as da
import xl_exe

OUT = os.path.join(os.environ['DW5_OUT'])
SPEC = {}


def spec(entry, package, texts, style, index=0, **kw):
    SPEC.setdefault(entry, []).append((package, index, [texts] if isinstance(texts, str) else texts, style, kw))


def no_captions(im):
    """1.7 and 1.8: small English captions beside the Chinese menu words; they would only repeat (and touch) ours."""
    return clear(im, (0, 0) + im.size)


def ordinal(im):
    """11.2: digits and the counter for places; English needs only the digits."""
    return clear(im, (715, 0, 800, 128))


def mobile(im):
    """4.16: labels of the closed mobile phone service."""
    for t, box in (('Mobile Site Key', (150, 20, 510, 58)), ('Password', (150, 126, 510, 166))):
        im = erase(im, box, 40, 2)
        im = write(im, t, box, 'dark', em=26)
    return im


def password_card(im):
    """11.4: the card with the password for the closed online ranking."""
    im = erase(im, (180, 20, 460, 66), 40, 2)
    im = write(im, 'Record Password', (180, 22, 460, 64), 'dark', em=32, cols=((58, 46, 32), (58, 46, 32)))
    im = erase(im, (60, 180, 600, 286), 40, 2)
    return paragraphs(im, (70, 186, 590, 286), 'You can register this record by visiting the address below on the Internet.\nMobile phones cannot be used.', em=23, step=30)


def lesson(title, text):
    def paint(im):
        im = erase(im, (26, 18, 330, 70), 45, 2)
        im = write(im, title, (32, 24, 330, 64), 'dark', 'left', 34, cols=((38, 30, 18), (38, 30, 18)))
        im = erase(im, (388, 70, 700, 350), 45, 2)
        return paragraphs(im, (394, 76, 694, 350), text)
    return paint


for k in (7, 8):
    spec(1, k, no_captions, None)
for k in (11, 12):
    spec(7, k, no_captions, None)
spec(2, 19, ['Use the directional buttons to adjust the brightness', 'until the bars below the line can no longer be seen.'],
     'plain', cols='auto', em=20, maxw=372)
spec(4, 9, 'MOBILE SITE LINK', 'title_caps', maxw=350, em=40)
spec(4, 16, mobile, None)
spec(7, 13, ['How fast can you defeat 100 enemies?', 'How many can you knock off in the time limit?',
             'How many can you defeat without being hit?', 'How many can you defeat in the time limit?',
             'Score points for enemies defeated in the time limit', 'How long can you keep the enemy out?'],
     'plain', cols='auto', align='right', em=20, maxw=430)
spec(11, 2, ordinal, None)
spec(11, 4, password_card, None)
for i, (a, b) in enumerate((
        ('Overview', 'Xtreme Mode is a challenge to see how many stages you can clear.\n\n*Life is not restored automatically '
         'after a stage.*\nUse the gold you earn in battle to buy recovery items at the General Store, so that you can '
         'fight on through more stages.'),
        ('Tip 1', '*When you start over, your abilities always return to their starting values.*\nPart of the iron you earned '
         'in earlier battles is carried over as bonus iron.\n\nWith iron you can strengthen weapons at the Blacksmith. '
         'Make good use of it.'),
        ('Tip 2', 'During the game you will have chances to obtain items to equip.\n\nThey have powerful effects, *but each '
         'is used up once you equip it.*\nChoose the right moment, such as a difficult stage or when your life is low.'),
        ('Tip 3', 'Officers can join you along the way.\n*Up to 6 can join you, and up to 3 can take part in a battle.*\n\n'
         'Officers in reserve recover a little life after each stage. Change officers to rest those who are low on '
         'life.'))):
    spec(17, 1, lesson(a, b), None, index=i)


# --- Musou Mode: entries made of one slot per officer (or per story) -------------
# These show the pictures of the US disc itself: it has the same slots and parts, at 2/3 of the size.
# PC entry: (US entry, parts with words)
SLOTS = {2163: (54, (1, 2)), 2165: (57, (3, 7)), 2166: (58, (1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12)), 2167: (59, (1,))}


def disc_art(entry, part, us, size):
    """The US picture on a sheet of the PC size."""
    k = da.K
    im = da.grown(tim2(us))
    sheet = Image.new('RGBA', (size[0] * k, size[1] * k), (0, 0, 0, 0))
    x = 0
    if (entry, part) == (2165, 7):  # a place on the map: centred there on PC (the DLL shows 180 of the width)
        box = im.getchannel('A').point(lambda v: 255 * (v > 40)).getbbox()
        x = round((180 * k - box[0] - box[2]) / 2)
    sheet.paste(im, (x, 0))
    return sheet


def build_slots(entry, preview=None):
    other, words = SLOTS[entry]
    raw, us = pc_archive().read(entry), unpack_slots(xl_archive().read(other))
    starts = [o for o in range(0, len(raw), SECTOR) if raw[o:o + 4] == b'LZP2' and u32(raw, o + 4)[0] == LZ_VER]
    room, out = starts[1] - starts[0], bytearray(raw)
    slots, done, shown = [bytearray(x) for x in unpack_slots(raw)], {}, []
    assert starts == [i * room for i in range(len(slots))] and len(raw) == room * len(slots) and len(us) == len(slots)

    def part_at(d, k):
        n = u32(d, 0)[0]
        s = u32(d, 4, n)
        o = align(4 + 4 * n, 16) + 16 * sum(s[:k])
        return o, o + 16 * s[k]
    for part in words:
        for slot, d in enumerate(slots):
            o, e = part_at(d, part)
            was, art = bytes(d[o:e]), us[slot][slice(*part_at(us[slot], part))]
            assert (was[:4] == b'GT1G') == (art[:4] == b'TIM2'), (entry, slot, part)
            if was[:4] != b'GT1G':
                continue  # this story has fewer battles
            if (was, art) not in done:
                tex = Pack(was)
                old = tex.image((0, 0))
                tex.store((0, 0), disc_art(entry, part, art, old.size))
                done[was, art] = bytes(tex.data)
                shown.append((old, tex.image((0, 0))))
            d[o:e] = done[was, art]
            assert len(done[was, art]) == e - o
    if preview:
        w, h = max(a.width for a, _ in shown), 0
        sheet = Image.new('RGBA', (2 * w + 8, sum(a.height for a, _ in shown)), (70, 90, 130, 255))
        for a, b in shown:
            sheet.alpha_composite(a, (0, h))
            sheet.alpha_composite(b, (w + 8, h))
            h += a.height
        sheet.convert('RGB').save(os.path.join(preview, '%d.png' % entry))
    for i, d in enumerate(slots):
        block = pack(bytes(d))
        if len(block) > room:
            block = pack(bytes(d), best=True)
        assert unpack(block) == d and len(block) <= room, (entry, i, len(block), room)
        out[i * room:(i + 1) * room] = block.ljust(room, b'\0')
    os.makedirs(os.path.join(OUT, 'entries_tex'), exist_ok=True)
    open(os.path.join(OUT, 'entries_tex', '%04d.bin' % entry), 'wb').write(out)
    return entry, len(done), []


def source(entry):
    p = os.path.join(OUT, 'entries', '%04d.bin' % entry)
    return open(p, 'rb').read() if os.path.exists(p) else pc_archive().read(entry)


def build(entry, preview=None):
    if entry in SLOTS:
        return build_slots(entry, preview)
    raw = source(entry)
    data = unpack(raw)
    tex, notes = Pack(data), []
    todo = [(k, i, ART[e, k, i], None, {}) for e, k, i in ART if e == entry]
    todo += [s for s in SPEC.get(entry, []) if (entry, s[0], s[1]) not in ART]
    for package, index, texts, style, kw in todo:
        key = package, index
        try:
            old = tex.image(key)
            if callable(texts):
                new = texts(old, tex) if texts.__code__.co_varnames[1:2] == ('tex',) else texts(old)
            else:
                new = relabel(old, texts, style, **kw)
        except Exception as e:
            notes.append('%d.%d.%d: %s: %s' % (entry, package, index, type(e).__name__, str(e)[:900]))
            continue
        tex.store(key, new)
        if preview:
            back = Image.new('RGBA', (old.width * 2 + 8, old.height), (70, 90, 130, 255))
            back.alpha_composite(old)
            back.alpha_composite(tex.image(key), (old.width + 8, 0))
            back.convert('RGB').save(os.path.join(preview, '%d_%d_%d.png' % (entry, package, index)))
    assert len(tex.data) == len(data)
    if not notes:
        out = bytes(tex.data)
        if raw[:4] == b'LZP2':
            out = pack(out)
            assert unpack(out) == bytes(tex.data)
        os.makedirs(os.path.join(OUT, 'entries_tex'), exist_ok=True)
        open(os.path.join(OUT, 'entries_tex', '%04d.bin' % entry), 'wb').write(out)
    return entry, len(todo), notes


if __name__ == '__main__':
    args, preview = sys.argv[1:], None
    if '--preview' in args:
        i = args.index('--preview')
        preview = args[i + 1]
        del args[i:i + 2]
        os.makedirs(preview, exist_ok=True)
    ids = [int(a) for a in args] or sorted(set(SPEC) | set(SLOTS) | {k[0] for k in ART})
    bad, t = 0, time.time()
    with ProcessPoolExecutor(min(4, len(ids))) as pool:
        for entry, n, notes in pool.map(build, ids, [preview] * len(ids)):
            print('entry %4d: %2d textures%s' % (entry, n, '' if not notes else ', PROBLEMS'))
            for x in notes:
                print('   ', x)
                bad += 1
    print('%d entries, %d problems, %.0f s' % (len(ids), bad, time.time() - t))
    sys.exit(bad > 0)
