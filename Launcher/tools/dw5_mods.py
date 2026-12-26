"""The mod library of an installed game: <game>\\dw5ude\\mods\\<folder>, each with

  mod.json                {"name": "...", "version": "...", "author": "...", "description": "..."}
  entries\\<number>.bin    0-2170: that entry of LINKDATA, 2171 and up: entry <number> - 2171 of LINKDAT2 (Edit and Destiny Mode)
  hd\\<crc>_<w>x<h>.dds    large pictures

  dw5_mods.py list | apply --game FOLDER
  dw5_mods.py set --game FOLDER --order A,B,C --on A,C       in this order; a mod further down wins
  dw5_mods.py add SOURCE | delete ID --game FOLDER

New entries are added behind the end of the installed game's own data file, and a new index leads to them. The index without mods is
kept in dw5ude\\base, so everything can be taken back. The data file is only touched when no other name leads to it: a file shared
with another folder is never changed."""
import argparse
import os
import re
import shutil
import struct

import dw5_common as c
import dw5_package

ARCHIVES = {'LINKDATA': 0, 'LINKDAT2': 2171}
SECTOR = 2048
ID = re.compile(r'[A-Za-z0-9][A-Za-z0-9 ._+()\[\]-]{0,63}')
ENTRY = re.compile(r'entries/([0-9]{1,4})\.bin')
MAX_ENTRY = 64 << 20


def base_index(game, name):
    return os.path.join(game, c.OWN, 'base', name + '.IDX')


def state_file(game):
    return os.path.join(game, c.OWN, 'mods.json')


def forget(game, name):
    s = c.read_json(state_file(game), {})
    s.get('applied', {}).pop(name, None)
    c.write_json(state_file(game), s)


def index(data):
    magic, n, total, _ = struct.unpack_from('<4s3I', data)
    if magic != b'SM4L' or len(data) < 16 + 16 * n:
        raise c.UserError('The index of the data file is damaged. Install the game again.')
    return [struct.unpack_from('<4I', data, 16 + 16 * i) for i in range(n)], total


def one(folder, id_):
    """What one mod holds. error: why it is not used."""
    m = dict(id=id_, folder=folder, name=id_, version='', author='', description='', entries={}, pictures=0, error='', notes=[])
    if not ID.fullmatch(id_) or id_ != id_.rstrip(' .'):
        m['error'] = 'The folder name has characters that are not allowed.'
        return m
    try:
        p = dw5_package.Package(folder)
        if 'mod.json' not in p.files:
            m['error'] = 'There is no mod.json in this folder.'
            return m
        info = dw5_package.manifest(p, 'mod.json')
        if info.get('game', 'dw5sp') != 'dw5sp':
            m['error'] = 'This mod is for another game (%s).' % info['game']
            return m
        m.update({k: info[k] for k in ('name', 'version', 'author', 'description') if info.get(k)})
        for f, size in sorted(p.files.items()):
            e = ENTRY.fullmatch(f.lower())
            if e:
                if not size or size > MAX_ENTRY:
                    m['error'] = '%s is empty or too large.' % f
                    return m
                if int(e[1]) in m['entries']:
                    m['error'] = 'Entry %d is in it twice.' % int(e[1])
                    return m
                m['entries'][int(e[1])] = p.real_file(f)
            elif f.lower().startswith('hd/') and f.lower().endswith('.dds'):
                why = dw5_package.dds_problem(f[3:], p.head(f, 128), size)
                if why:
                    m['error'] = '%s: %s.' % (f, why)
                    return m
                m['pictures'] += 1
            elif f.lower() != 'mod.json' and not f.lower().endswith(('.txt', '.md', '.png', '.jpg')):
                m['notes'].append('%s is not used: the game can only take entries and large pictures.' % f)
        if not m['entries'] and not m['pictures']:
            m['error'] = 'There is nothing in it that the game can use.'
    except c.UserError as e:
        m['error'] = str(e)
    return m


def library(game):
    root = os.path.join(c.data(game), 'mods')
    ids = sorted((d for d in os.listdir(root) if os.path.isdir(os.path.join(root, d)) and not d.startswith('.')), key=str.lower) if os.path.isdir(root) else []
    s = c.read_json(state_file(game), {})
    order = [i for i in s.get('order', []) if i in ids]
    out = []
    for i in order + [i for i in ids if i not in order]:
        m = one(os.path.join(root, i), i)
        m['enabled'] = i in s.get('on', [])
        out.append(m)
    limits(game, out)
    return out


def split(number):
    return ('LINKDATA', number) if number < ARCHIVES['LINKDAT2'] else ('LINKDAT2', number - ARCHIVES['LINKDAT2'])


def conflicts(mods):
    """Everything that more than one mod which is on brings: what, the mods in order; the last one wins."""
    who = {}
    for m in mods:
        if m['enabled'] and not m['error']:
            for n in m['entries']:
                who.setdefault('Data entry %d' % n, []).append(m['id'])
            hd = os.path.join(m['folder'], 'hd')
            for f in os.listdir(hd) if m['pictures'] else ():
                if f.lower().endswith('.dds'):
                    who.setdefault('Picture ' + f.lower()[:-4], []).append(m['id'])
    return [{'what': k, 'mods': v} for k, v in sorted(who.items()) if len(v) > 1]


def limits(game, mods):
    """Notes and errors that depend on this game's data files."""
    rows = {}
    for name in ARCHIVES:
        p = base_index(game, name)
        if not os.path.exists(p):
            p = os.path.join(c.data(game), 'linkdata', name + '.IDX')
        try:
            with open(p, 'rb') as h:
                rows[name] = index(h.read())[0]
        except (OSError, struct.error, c.UserError):
            rows[name] = []
    for m in mods:
        for n in () if m['error'] else m['entries']:
            name, i = split(n)
            if i >= len(rows[name]):
                m['error'] = 'Entry %d does not exist in this game%s.' % (n, '' if rows[name] else ' (Edit and Destiny Mode are not installed)')
                break
            if os.path.getsize(m['entries'][n]) > 2 * max(rows[name][i][2], SECTOR):
                m['notes'].append('Entry %d is much larger than the one of the game; the game may not have the room for it.' % n)


def shown(game):
    mods = library(game)
    s = c.read_json(state_file(game), {})
    return {'mods': [dict({k: v for k, v in m.items() if k != 'entries'}, entries=len(m['entries'])) for m in mods], 'conflicts': conflicts(mods),
            'changed': wanted(mods) != {k: v for k, v in s.get('applied', {}).items() if v}}


def wanted(mods):
    """archive -> {entry: [mod, size, time]} of what the mods that are on bring; the last one wins."""
    out = {}
    for m in mods:
        if m['enabled'] and not m['error']:
            for n, p in m['entries'].items():
                name, i = split(n)
                st = os.stat(p)
                out.setdefault(name, {})[str(i)] = [m['id'], st.st_size, st.st_mtime_ns]
    return out


def apply(game):
    """The data files and pictures of the game become what the library says."""
    import hdlayers
    mods = library(game)
    want = wanted(mods)
    for name in ARCHIVES:
        state = c.read_json(state_file(game), {})
        if want.get(name, {}) != (state.get('applied') or {}).get(name, {}):
            archive(game, name, want.get(name, {}), {split(n)[1]: p for m in mods if m['enabled'] and not m['error']
                                                     for n, p in m['entries'].items() if split(n)[0] == name})
    pictures = hdlayers.reconcile(game)
    return dict(shown(game), pictures=pictures)


def archive(game, name, want, files):
    big, idx, base = (os.path.join(c.data(game), 'linkdata', name + e) for e in ('.BIN', '.IDX')), None, base_index(game, name)
    big, idx = big
    c.need_closed(game)
    if not os.path.exists(base):
        raise c.UserError('This game was not installed by this launcher: its data file is shared with another folder or not known, and is not '
                          'changed. Install the game on the Install page to use mods with data entries.')
    if os.stat(big).st_nlink != 1:
        raise c.UserError("%s.BIN is shared with another folder and is not changed. Install the game again to give it a file of its own." % name)
    with open(base, 'rb') as h:
        plain = h.read()
    rows, total = index(plain)
    end = total * SECTOR
    if os.path.getsize(big) < end:
        raise c.UserError('%s.BIN is shorter than its index says. Install the game again.' % name)
    size = sum(-(-os.path.getsize(p) // SECTOR) * SECTOR for p in files.values())
    if c.free_space(game) < size + (100 << 20):
        raise c.UserError('There is not enough space for the mods (%s).' % c.size_text(size))

    def note(v):
        s = c.read_json(state_file(game), {})
        s.setdefault('applied', {})[name] = v
        c.write_json(state_file(game), s)
    # First the index without mods, so that whatever happens meanwhile the game has a whole data file.
    note(None)
    c.write_atomic(idx, plain)
    new = bytearray(plain)
    with open(big, 'r+b') as h:
        h.truncate(end)
        h.seek(end)
        for k, (i, p) in enumerate(sorted(files.items())):
            c.check_cancel()
            with open(p, 'rb') as g:
                d = g.read()
            n = -(-len(d) // SECTOR)
            h.write(d.ljust(n * SECTOR, b'\0'))
            struct.pack_into('<4I', new, 16 + 16 * i, total, n, len(d), 0)
            total += n
            c.progress(k + 1, len(files), 'Adding what the mods bring')
        h.flush()
        os.fsync(h.fileno())
    struct.pack_into('<I', new, 8, total)
    with open(big, 'rb') as h:
        for i, p in files.items():
            s, _, n, _ = struct.unpack_from('<4I', new, 16 + 16 * i)
            h.seek(s * SECTOR)
            with open(p, 'rb') as g:
                if h.read(n) != g.read():
                    raise c.UserError('The mods were not written correctly. Check the drive. The game is as it was without mods.')
    if files:
        c.write_atomic(idx, bytes(new))
    note(want)


def put(game, order, on):
    s = c.read_json(state_file(game), {})
    ids = [m['id'] for m in library(game)]
    for i in list(order) + list(on):
        if i not in ids:
            raise c.UserError('There is no mod "%s".' % i)
    s['order'] = list(dict.fromkeys(order)) + [i for i in ids if i not in order]
    s['on'] = [i for i in s['order'] if i in on]
    c.write_json(state_file(game), s)
    return shown(game)


def add(game, source):
    """A mod from a folder or a zip goes into the library, off at first."""
    p = dw5_package.Package(source)
    try:
        if 'mod.json' not in p.files:
            raise c.UserError('There is no mod.json in it, so this is not a mod for this launcher.')
        name = os.path.splitext(os.path.basename(os.path.normpath(source)))[0] if p.zip else os.path.basename(os.path.normpath(source))
        id_ = (re.sub(r'[^A-Za-z0-9 ._+()\[\]-]+', '_', name).lstrip(' ._+()[]-')[:64] or 'mod').rstrip(' .') or 'mod'
        root = os.path.join(c.data(game), 'mods')
        dst, tmp = os.path.join(root, id_), os.path.join(root, '.new')
        if os.path.exists(dst):
            raise c.UserError('There is a mod "%s" already. Take it away first to replace it.' % id_)
        size = sum(p.files.values())
        if c.free_space(game) < size + (100 << 20):
            raise c.UserError('There is not enough space for this mod (%s).' % c.size_text(size))
        shutil.rmtree(tmp, ignore_errors=True)
        os.makedirs(tmp)
        try:
            for i, n in enumerate(p.files):
                c.check_cancel()
                if dw5_package.bad_path(n):
                    raise c.UserError('The file name "%s" is not allowed.' % n[:80])
                d = p.read(n)
                f = os.path.join(tmp, *n.split('/'))
                os.makedirs(os.path.dirname(f), exist_ok=True)
                with open(f, 'xb') as h:
                    h.write(d)
                c.progress(i + 1, len(p.files), 'Taking over the mod')
            m = one(tmp, 'mod')
            if m['error']:
                raise c.UserError(m['error'])
            os.rename(tmp, dst)
        except BaseException:
            shutil.rmtree(tmp, ignore_errors=True)
            raise
    finally:
        p.close()
    return dict(shown(game), added=id_)


def delete(game, id_):
    m = next((m for m in library(game) if m['id'] == id_), None)
    if not m:
        raise c.UserError('There is no mod "%s".' % id_)
    s = c.read_json(state_file(game), {})
    if id_ in s.get('on', []):
        s['on'].remove(id_)
        c.write_json(state_file(game), s)
        apply(game)
    folder = m['folder']
    if os.path.islink(folder) or os.path.isjunction(folder):        # only the way to it, never what is behind
        os.rmdir(folder)
    else:
        shutil.rmtree(folder)
    return shown(game)


def main(argv):
    p = argparse.ArgumentParser()
    p.add_argument('what', choices=['list', 'apply', 'set', 'add', 'delete'])
    p.add_argument('source', nargs='?')
    p.add_argument('--game', required=True)
    p.add_argument('--order', default='')
    p.add_argument('--on', default='')
    a = p.parse_args(argv)
    game = c.game_folder(a.game)
    many = lambda s: [x for x in s.split(',') if x]
    if a.what in ('add', 'delete') and not a.source:
        raise c.UserError('Choose a mod.')
    return {'list': lambda: shown(game), 'apply': lambda: apply(game), 'set': lambda: put(game, many(a.order), many(a.on)),
            'add': lambda: add(game, a.source), 'delete': lambda: delete(game, a.source)}[a.what]()


if __name__ == '__main__':
    c.run_tool(main)
