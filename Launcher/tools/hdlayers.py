"""The large pictures of an installed game come from up to four places, and each keeps its own files:

  <game>\\dw5ude\\layers\\hd\\own   what lay in hd\\ and is not from here: our redrawn words, or pictures the player put there
  <game>\\dw5ude\\hdmake           the pictures made on this PC (dw5_hdmake.py): hd_pack, and over it hd, the redrawn ones
  <game>\\dw5ude\\layers\\hd\\pack  an imported HD pack
  <game>\\dw5ude\\mods\\<mod>\\hd    mods that are on, in their order

dw5ude\\hd itself, which the DLL reads, only holds second names (hard links) of the file on top: mods over pack over made over own. So taking a pack
or a mod away brings back what was under it. reconcile() can be stopped anywhere and run again.

hd_empires\\ holds the pictures that only Empires has. The same way, kind 'hd_empires', but no mods, and hdmake\\hd_empires."""
import os

import dw5_common as c
from dw5_package import HD_NAME


KINDS = ('hd', 'hd_empires')


def folder(game, layer, kind='hd'):
    return os.path.join(game, c.OWN, 'layers', kind, layer)


def names(path):
    try:
        return {f.lower() for f in os.listdir(path) if HD_NAME.fullmatch(f.lower())}
    except FileNotFoundError:
        return set()


def key(path):
    s = os.stat(path)
    return [s.st_size, s.st_mtime_ns]


def same(src, dst):
    """Whether dst is src: its second name, or a copy where the drive has no hard links. Pictures of one size have equally long files, and those
    of one pack often the same time, so a copy is also looked into."""
    if os.path.samefile(src, dst):
        return True
    if key(src) != key(dst) or os.stat(dst).st_nlink > 1:
        return False
    with open(src, 'rb') as a, open(dst, 'rb') as b:
        size = os.path.getsize(src)
        for at in (0, size // 2, max(0, size - 65536)):       # the end holds the small steps of a picture: they differ when anything in it does
            a.seek(at), b.seek(at)
            if a.read(65536) != b.read(65536):
                return False
    return True


def state_file(game, kind='hd'):
    return os.path.join(game, c.OWN, 'layers', kind, 'state.json')


def mend(game, kind='hd'):
    """An exchange of the pack that was cut off: the old one comes back when the new one is not in place."""
    pack, old = folder(game, 'pack', kind), folder(game, 'pack.old', kind)
    if os.path.isdir(old) and not os.path.isdir(pack):
        os.rename(old, pack)


def hidden(game):
    """Whether the player keeps the pictures made on this PC out of the game."""
    return os.path.exists(os.path.join(game, c.OWN, 'hdmake', 'hidden'))


def hide(game, on):
    p = os.path.join(game, c.OWN, 'hdmake', 'hidden')
    if on:
        c.write_atomic(p, '')
    elif os.path.exists(p):
        os.remove(p)


def layers(game, kind='hd'):
    """From the bottom up: (name, folder, files)."""
    import dw5_mods
    out = [('own', folder(game, 'own', kind))]
    if not hidden(game):
        out += [('made', os.path.join(game, c.OWN, 'hdmake', k)) for k in (('hd_pack', 'hd') if kind == 'hd' else (kind,))]
    out.append(('pack', folder(game, 'pack', kind)))
    if kind == 'hd':
        out += [('mod ' + m['id'], os.path.join(m['folder'], 'hd')) for m in dw5_mods.library(game) if m['enabled'] and not m['error']]
    return [(n, p, names(p)) for n, p in out]


def reconcile(game, kind='hd', quiet=False):
    """hd\\ (or hd_empires\\) becomes what the layers say. Returns how many pictures it has."""
    mend(game, kind)
    hd, own = os.path.join(c.data(game), kind), folder(game, 'own', kind)
    state = c.read_json(state_file(game, kind), {})
    stack = layers(game, kind)
    present = names(hd)
    if not present and not any(f for _, _, f in stack):
        return 0
    # first keep what others put into hd\: neither the file we put there nor one of a layer
    adopted = 0
    for f in sorted(present):
        p = os.path.join(hd, f)
        if state.get(f) == key(p) or any(f in files and os.path.samefile(p, os.path.join(at, f)) for _, at, files in stack):
            continue
        c.place(p, os.path.join(own, f))
        adopted += 1
    if adopted:
        c.log('%d pictures that were in %s are kept aside.' % (adopted, kind))
        stack = layers(game, kind)
    top = {}
    for _, at, files in stack:
        for f in files:
            top[f] = os.path.join(at, f)
    new = {}
    for i, f in enumerate(sorted(top)):
        dst = os.path.join(hd, f)
        if not (f in present and same(top[f], dst)):
            if f in state:              # until the end the state must not know a file that is not there yet
                state.pop(f)
            c.place(top[f], dst)
        new[f] = key(dst)
        if i % 50 == 0 and not quiet:
            c.progress(i, len(top), 'Putting the pictures in place')
    # the state first knows both: whatever of it is still in hd is from here
    c.write_json(state_file(game, kind), {**{f: state[f] for f in state if f in present}, **new})
    for f in present - set(top):
        os.remove(os.path.join(hd, f))
    c.write_json(state_file(game, kind), new)
    if not top and kind != 'hd':
        try:
            os.rmdir(hd)
        except OSError:         # something else lies in it
            pass
    return len(top)
