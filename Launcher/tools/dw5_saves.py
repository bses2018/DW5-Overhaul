"""Brings a PlayStation 2 save of Xtreme Legends into the PC save, with a backup first.

  dw5_saves.py status  --pc SAVE
  dw5_saves.py preview SOURCE --pc SAVE --game FOLDER --xl ISO [--destiny]      changes nothing
  dw5_saves.py import  SOURCE --pc SAVE --game FOLDER --xl ISO [--destiny] --expect HASH
  dw5_saves.py backup  --pc SAVE
  dw5_saves.py restore NAME --pc SAVE

SOURCE is only read. Backups lie in the folder Savedata_backups beside the save's folder; the launcher never deletes one. --expect is
the hash that preview gave: when the save has changed since, nothing is written. What goes where is decided by ps2save.py."""
import argparse
import datetime
import hashlib
import os
import re
import struct
import sys

import dw5_common as c
from dw5_install import PIPELINE, disc_problem

MAX_CARD = 80 << 20
NAME = re.compile(r'save_[0-9]{4}-[0-9]{2}-[0-9]{2}_[0-9]{6}(_[0-9]+)?_(import|restore|manual)\.dat')
PC_SIZE = 0xB3B0


def backups(pc):
    return os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(pc))), 'Savedata_backups')


def read(path, limit, what):
    if not os.path.isfile(path):
        raise c.UserError('There is no %s at %s.' % (what, path))
    if os.path.getsize(path) > limit:
        raise c.UserError('This file is too large to be a %s.' % what)
    with open(path, 'rb') as h:
        return h.read()


def read_pc(path):
    if not os.path.isfile(path):
        raise c.UserError('There is no PC save yet. Start the game once and save, then come back.')
    d = read(path, 1 << 20, 'PC save')
    if len(d) != PC_SIZE:
        raise c.UserError('The PC save has an unexpected size (%d bytes) and is left alone.' % len(d))
    return d


def game_running():
    """The save belongs to every copy of the game, so any that runs counts."""
    import subprocess
    out = subprocess.run(['tasklist', '/FO', 'CSV', '/NH'], capture_output=True, text=True, errors='replace', creationflags=subprocess.CREATE_NO_WINDOW).stdout
    return c.EXE.lower() in out.lower() or 'shin sangokumusou 4 speci' in out.lower()


def merged(a):
    why = disc_problem(a.xl, 'xl')
    if why:
        raise c.UserError('Names and starting values come from the Xtreme Legends disc. ' + why)
    os.environ.update(DW5_GAME=c.game_folder(a.game), DW5_XL_ISO=a.xl)
    sys.path.insert(0, PIPELINE)
    import ps2save
    pc = read_pc(a.pc)
    read(a.source, MAX_CARD, 'memory card or save')
    try:
        out, say, notes = ps2save.merge(pc, ps2save.read_source(a.source), ps2save.Names(), a.destiny)
    except ps2save.SaveError as e:
        t = str(e)
        raise c.UserError(t[0].upper() + t[1:] + '.') from e
    except (struct.error, IndexError, KeyError, UnicodeDecodeError) as e:
        raise c.UserError('The memory card or save is damaged.') from e
    if len(out) != PC_SIZE:
        raise c.UserError('The result has a wrong size; nothing was written.')
    count = [[say.count(s), s] for s in dict.fromkeys(say)]
    return pc, out, {'changes': count, 'notes': [n[0].upper() + n[1:] for n in notes], 'expect': digest(pc)}


def digest(d):
    return hashlib.sha256(d).hexdigest()


def keep(pc, data, why):
    """A backup that is written, read back, and never takes the place of another."""
    folder = backups(pc)
    os.makedirs(folder, exist_ok=True)
    stamp = datetime.datetime.now().strftime('save_%Y-%m-%d_%H%M%S')
    for k in range(1000):
        p = os.path.join(folder, '%s%s_%s.dat' % (stamp, '_%d' % k if k else '', why))
        try:
            with open(p, 'xb') as h:
                h.write(data)
                h.flush()
                os.fsync(h.fileno())
            break
        except FileExistsError:
            continue
    with open(p, 'rb') as h:
        if h.read() != data:
            raise c.UserError('The backup could not be written correctly. The save was not changed.')
    return os.path.basename(p)


def listed(pc):
    folder, out = backups(pc), []
    for f in sorted(os.listdir(folder), reverse=True) if os.path.isdir(folder) else ():
        p = os.path.join(folder, f)
        if NAME.fullmatch(f) and os.path.isfile(p):
            out.append({'name': f, 'time': os.path.getmtime(p), 'ok': os.path.getsize(p) == PC_SIZE, 'why': f[:-4].rsplit('_', 1)[1],
                        'when': '%s %s:%s' % (f[5:15], f[16:18], f[18:20])})
    return out


def status(pc):
    there = os.path.isfile(pc)
    return {'exists': there, 'ok': there and os.path.getsize(pc) == PC_SIZE, 'path': os.path.abspath(pc), 'folder': backups(pc),
            'when': datetime.datetime.fromtimestamp(os.path.getmtime(pc)).strftime('%Y-%m-%d %H:%M') if there else '', 'backups': listed(pc)}


def main(argv):
    p = argparse.ArgumentParser()
    p.add_argument('what', choices=['status', 'preview', 'import', 'backup', 'restore'])
    p.add_argument('source', nargs='?')
    p.add_argument('--pc', required=True)
    p.add_argument('--game', default='')
    p.add_argument('--xl', default='')
    p.add_argument('--destiny', action='store_true')
    p.add_argument('--expect', default='')
    a = p.parse_args(argv)
    if a.what == 'status':
        return status(a.pc)
    if a.what == 'backup':
        return dict(status(a.pc), kept=keep(a.pc, read_pc(a.pc), 'manual')) | {'backups': listed(a.pc)}
    if not a.source:
        raise c.UserError('Choose a file.')
    if a.what == 'preview':
        return merged(a)[2]
    if os.environ.get('DW5_TEST_RUNNING', '') == '1' or (not os.environ.get('DW5_TEST_RUNNING') and game_running()):
        raise c.UserError('Dynasty Warriors 5 is running. Close the game first: it would write its own save over this one.')
    if a.what == 'import':
        pc, out, report = merged(a)
        if a.expect and a.expect != report['expect']:
            raise c.UserError('The PC save has changed since it was looked at. Look again before importing.')
        if out == pc:
            return dict(report, kept='', **status(a.pc))
        why = 'import'
    else:
        if not NAME.fullmatch(a.source):
            raise c.UserError('This is not one of the backups.')
        out = read(os.path.join(backups(a.pc), a.source), 1 << 20, 'backup')
        if len(out) != PC_SIZE:
            raise c.UserError('This backup is damaged and is not used.')
        pc = read(a.pc, 1 << 20, 'PC save') if os.path.isfile(a.pc) else None
        report, why = {}, 'restore'
    kept = keep(a.pc, pc, why) if pc is not None else ''
    c.write_atomic(a.pc, out)
    with open(a.pc, 'rb') as h:
        if h.read() != out:
            raise c.UserError('The save was not written correctly. The backup is %s.' % kept)
    return dict(report, kept=kept, **status(a.pc))


if __name__ == '__main__':
    c.run_tool(main)
