"""Large pictures from somebody's pack, a folder or a zip.

  dw5_hdpack.py inspect SOURCE [--game FOLDER]     what is in it, and what of it can be used
  dw5_hdpack.py import SOURCE --game FOLDER        takes the place of the pack that is there
  dw5_hdpack.py remove --game FOLDER               the pictures it had replaced come back
  dw5_hdpack.py status --game FOLDER

A pack is a set of <crc>_<width>x<height>.dds (DXT1 or DXT5), loose or in a folder hd: both games use them. Those that only
Empires has lie in a folder hd_empires. One of the two folders is enough. If its maker likes, a pack.json:
  {"format": 1, "game": "dw5sp", "name": "...", "version": "...", "author": "...", "description": "...", "scale": "4x"}"""
import argparse
import os
import shutil

import dw5_common as c
import hdlayers
from dw5_package import Package, dds_problem, manifest
from hdlayers import KINDS


def look(source):
    """(package, {'hd': {picture: its name in the package}, 'hd_empires': the same}, info, problems)"""
    p = Package(source)
    info = manifest(p, 'pack.json')
    if info.get('format', '1') != '1':
        raise c.UserError('This pack was made for a newer launcher (format %s).' % info['format'])
    if info.get('game', 'dw5sp') != 'dw5sp':
        raise c.UserError('This pack is for another game (%s).' % info['game'])
    sets, bad = {k: {} for k in KINDS}, []
    alone = os.path.splitext(os.path.basename(os.path.abspath(source)))[0].lower() == 'hd_empires'     # that folder itself was chosen
    wanted = [n for n in p.files if n.lower().endswith('.dds')]
    for i, n in enumerate(wanted):
        c.check_cancel()
        *where, f = n.lower().split('/')
        kind = 'hd_empires' if 'hd_empires' in where or (alone and 'hd' not in where) else 'hd'
        why = dds_problem(f, p.head(n, 128), p.files[n], kind == 'hd_empires')
        if why:
            bad.append('%s: %s' % (n[:80], why))
        elif f in sets[kind]:
            raise c.UserError('The picture %s is in this pack twice. Choose the folder with the pictures for this game only.' % f)
        else:
            sets[kind][f] = n
        c.progress(i + 1, 2 * len(wanted), 'Checking the pictures')
    other = len(p.files) - len(wanted) - ('pack.json' in p.files)
    if not any(sets.values()):
        raise c.UserError('There is no picture for this game in it.' + (' First problem: ' + bad[0] if bad else ' Pictures have names like 0023bd37_128x128.dds.'))
    return p, sets, info, bad, other


def files_of(sets):
    return [n for s in sets.values() for n in s.values()]


def describe(p, sets, info, bad, other):
    """count and bytes: of both games together; empires: how many are only for Empires."""
    every = files_of(sets)
    return {'info': info, 'count': len(every), 'empires': len(sets['hd_empires']), 'bytes': sum(p.files[n] for n in every), 'bad': bad[:20], 'bad_count': len(bad),
            'other': other, 'zip': bool(p.zip)}


def inspect(source, game=None):
    p, sets, info, bad, other = look(source)
    d = describe(p, sets, info, bad, other)
    p.close()
    if game:
        d['replaces'] = sum(len(hdlayers.names(os.path.join(c.data(game), k)) & set(s)) for k, s in sets.items())
        d['free'] = c.free_space(game)
        d['linked'] = not d['zip'] and c.can_link(p.real_file(files_of(sets)[0]), game)
    return d


def status(game):
    at = {k: hdlayers.folder(game, 'pack', k) for k in KINDS}
    files = {k: hdlayers.names(at[k]) for k in KINDS}
    info = {k: c.read_json(os.path.join(at[k], 'pack.json'), {}) if files[k] else {} for k in KINDS}
    return {'installed': any(files.values()), 'count': sum(map(len, files.values())), 'empires': len(files['hd_empires']),
            'bytes': sum(os.path.getsize(os.path.join(at[k], f)) for k in KINDS for f in files[k]),
            'info': info['hd' if files['hd'] else 'hd_empires'],
            'empires_info': info['hd_empires'] if files['hd'] and files['hd_empires'] and info['hd_empires'] != info['hd'] else {},
            'own': sum(len(hdlayers.names(hdlayers.folder(game, 'own', k))) for k in KINDS), 'shown': len(hdlayers.names(os.path.join(c.data(game), 'hd')))}


def take(source, game):
    """Only the half that the pack has is exchanged: one with nothing but hd_empires leaves the pack in hd alone."""
    c.need_closed(game)
    for k in KINDS:
        hdlayers.mend(game, k)
    p, sets, info, bad, other = look(source)
    kinds = [k for k in KINDS if sets[k]]
    if not p.zip and os.path.normcase(os.path.realpath(source)).startswith(os.path.normcase(os.path.realpath(c.data(game))) + os.sep):
        raise c.UserError('This folder belongs to the installed game. Choose the folder of the pack.')
    every = files_of(sets)
    link = not p.zip and c.can_link(p.real_file(every[0]), game)
    size = sum(p.files[n] for n in every)
    if not link and c.free_space(game) < size + (200 << 20):
        raise c.UserError('There is not enough space: the pack needs %s, %s are free.' % (c.size_text(size), c.size_text(c.free_space(game))))
    at = lambda layer, k: hdlayers.folder(game, layer, k)
    for k in KINDS:
        shutil.rmtree(at('pack.new', k), ignore_errors=True)
    done = 0
    try:
        for k in kinds:
            os.makedirs(at('pack.new', k))
            for f, n in sorted(sets[k].items()):
                c.check_cancel()
                dst = os.path.join(at('pack.new', k), f)
                if p.zip:
                    d = p.read(n)
                    why = dds_problem(f, d[:128], len(d), k == 'hd_empires')
                    if why:
                        raise c.UserError('%s: %s' % (n[:80], why))
                    with open(dst, 'xb') as h:
                        h.write(d)
                else:
                    c.place(p.real_file(n), dst, link)
                done += 1
                c.progress(len(every) + done, 2 * len(every), 'Taking over the pictures')
            c.write_json(os.path.join(at('pack.new', k), 'pack.json'), info)
    except BaseException:
        for k in kinds:
            shutil.rmtree(at('pack.new', k), ignore_errors=True)
        raise
    finally:
        p.close()
    # What others put into hd is taken aside while the new pack is not there yet: later a picture that is one file with one of the
    # pack's (a second name for it) could no longer be told from the pack's own.
    for k in kinds:
        hdlayers.reconcile(game, k)
    # from here on nothing is asked any more: the old pack goes, the new one comes, hd follows
    for k in kinds:
        pack, old = at('pack', k), at('pack.old', k)
        shutil.rmtree(old, ignore_errors=True)
        if os.path.isdir(pack):
            os.rename(pack, old)
        os.rename(at('pack.new', k), pack)
        hdlayers.reconcile(game, k)
        shutil.rmtree(old, ignore_errors=True)
    return dict(describe(p, sets, info, bad, other), **{'status': status(game)})


def remove(game):
    c.need_closed(game)
    for k in KINDS:
        hdlayers.mend(game, k)
        pack, old, gone = (hdlayers.folder(game, n, k) for n in ('pack', 'pack.old', 'pack.gone'))
        if os.path.isdir(pack):
            hdlayers.reconcile(game, k)     # what others put there meanwhile is kept first
            shutil.rmtree(gone, ignore_errors=True)
            os.rename(pack, gone)
            hdlayers.reconcile(game, k)
            shutil.rmtree(gone, ignore_errors=True)
        shutil.rmtree(old, ignore_errors=True)
    return {'status': status(game)}


def main(argv):
    p = argparse.ArgumentParser()
    p.add_argument('what', choices=['inspect', 'import', 'remove', 'status'])
    p.add_argument('source', nargs='?')
    p.add_argument('--game')
    a = p.parse_args(argv)
    game = c.game_folder(a.game) if a.game else None
    if a.what in ('inspect', 'import') and not a.source:
        raise c.UserError('Choose a pack.')
    if a.what == 'inspect':
        return inspect(a.source, game)
    if not game:
        raise c.UserError('Choose the installed game first.')
    return {'import': lambda: take(a.source, game), 'remove': lambda: remove(game), 'status': lambda: status(game)}[a.what]()


if __name__ == '__main__':
    c.run_tool(main)
