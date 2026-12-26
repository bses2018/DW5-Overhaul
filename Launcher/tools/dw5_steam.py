"""The edition as a game of its own in the player's Steam library ("Add a Non-Steam Game", done for them).

  dw5_steam.py status --exe LAUNCHER
  dw5_steam.py add    --exe LAUNCHER [--close]
  dw5_steam.py remove --exe LAUNCHER [--close]                --steam FOLDER: another Steam than the one in the registry (tests)

It is about the account that is signed in (or was last) and no other: names and other accounts are not read out, shown or passed on.
Steam keeps these games in userdata\\<user>\\config\\shortcuts.vdf and writes that file itself while it runs, so nothing is written then.
--close: Steam is asked to end first, in its own way (steam.exe -shutdown); the launcher starts it again.
Everything of other games stays byte for byte, a copy of the file is made before every change. Nothing goes over the network."""
import argparse
import ctypes
import os
import re
import struct
import subprocess
import time
import zlib

import dw5_common as c

NAME = 'Dynasty Warriors 5 Ultimate Definitive Edition'
OPTIONS = '--play'
FIRST_ID = 76561197960265728        # Steam's long number of a user minus this is the name of the user's folder
STRANGE = 'Steam\'s list of added games (%s) is not in the form this launcher knows. It was left as it is. Add the launcher in Steam: "Games", "Add a Non-Steam Game".'


# --- the file: 0 name\0 children 8 = a map, 1 name\0 text\0, 2 name\0 four bytes, 3 the same, 7 eight bytes ---------------------------

class Strange(Exception):
    pass


def text_end(d, at):
    e = d.find(b'\0', at)
    if e < 0:
        raise Strange()
    return e


def fields(d, at):
    """The members of the map whose first one is at 'at': (type, name, start, start of the value, end), and where its end mark is."""
    out = []
    while True:
        if at >= len(d):
            raise Strange()
        kind, start = d[at], at
        if kind == 8:
            return out, at
        e = text_end(d, at + 1)
        name, at = d[at + 1:e], e + 1
        value = at
        if kind == 0:
            at = fields(d, at)[1] + 1
        elif kind == 1:
            at = text_end(d, at) + 1
        elif kind in (2, 3, 4, 6):
            at += 4
        elif kind in (7, 10):
            at += 8
        else:
            raise Strange()
        if at > len(d):
            raise Strange()
        out.append((kind, name, start, value, at))


def games(d):
    """The entries of the file, as (kind, name, start, value, end), and where the end mark of their list is."""
    try:
        top, end = fields(d, 0)
    except RecursionError:
        raise Strange()
    if len(top) != 1 or top[0][0] != 0 or top[0][1].lower() != b'shortcuts' or d[end:] != b'\x08':
        raise Strange()
    rows, mark = fields(d, top[0][3])
    if any(r[0] != 0 for r in rows):
        raise Strange()
    return rows, mark


def member(d, row, name, kind=1):
    for f in fields(d, row[3])[0]:
        if f[1].lower() == name.lower() and f[0] == kind:
            return f
    return None


def text(d, row, name):
    f = member(d, row, name)
    return d[f[3]:f[4] - 1].decode('utf-8', 'replace') if f else ''


def number(d, row, name):
    f = member(d, row, name, 2)
    return struct.unpack_from('<I', d, f[3])[0] if f else 0


def program(d, row):
    return text(d, row, b'Exe').strip().strip('"')


def ours(d, row, exe):
    """Our entry, also after the launcher was moved or the player gave it another name."""
    p = program(d, row)
    return os.path.normcase(p) == os.path.normcase(exe) or os.path.basename(p).lower() == os.path.basename(exe).lower() == 'dw5launcher.exe'


def values(exe):
    folder = os.path.dirname(exe)
    return {b'Exe': '"%s"' % exe, b'StartDir': '"%s\\"' % folder.rstrip('\\'), b'icon': exe, b'LaunchOptions': OPTIONS}


def new_entry(index, exe, taken):
    v = values(exe)
    number_ = zlib.crc32((v[b'Exe'] + NAME).encode()) | 0x80000000
    while number_ in taken:
        number_ = (number_ + 1) & 0xFFFFFFFF | 0x80000000
    s = lambda k, t: b'\1' + k + b'\0' + t.encode() + b'\0'
    n = lambda k, x: b'\2' + k + b'\0' + struct.pack('<I', x)
    return (b'\0' + str(index).encode() + b'\0' + n(b'appid', number_) + s(b'AppName', NAME) + s(b'Exe', v[b'Exe']) + s(b'StartDir', v[b'StartDir']) +
            s(b'icon', v[b'icon']) + s(b'ShortcutPath', '') + s(b'LaunchOptions', OPTIONS) + n(b'IsHidden', 0) + n(b'AllowDesktopConfig', 1) +
            n(b'AllowOverlay', 1) + n(b'OpenVR', 0) + n(b'Devkit', 0) + s(b'DevkitGameID', '') + n(b'DevkitOverrideAppID', 0) + n(b'LastPlayTime', 0) +
            s(b'FlatpakAppID', '') + b'\0tags\0\x08' + b'\x08')


def added(d, exe):
    """The file with our entry in it once; the player's own name, tags and other marks on it stay."""
    d = d or b'\0shortcuts\0\x08\x08'
    rows, mark = games(d)
    mine = [r for r in rows if ours(d, r, exe)]
    if not mine:
        used = [int(r[1]) for r in rows if r[1].isdigit()]
        e = new_entry(max(used + [-1]) + 1, exe, {number(d, r, b'appid') for r in rows})
        return d[:mark] + e + d[mark:]
    for r in mine[:0:-1]:       # there twice: one stays
        d = without(d, r)
    r = [r for r in games(d)[0] if ours(d, r, exe)][0]
    for k, v in values(exe).items():
        f = member(d, r, k)
        new = b'\1' + (f[1] if f else k) + b'\0' + v.encode() + b'\0'
        d = d[:f[2]] + new + d[f[4]:] if f else d[:r[3]] + new + d[r[3]:]
        r = [x for x in games(d)[0] if x[2] == r[2]][0]
    return d


def without(d, row):
    """The file without this entry; the numbers of those behind it close up, nothing else of them changes."""
    rows, _ = games(d)
    out, at = b'', 0
    for i, r in enumerate(rows):
        if r[2] == row[2]:
            out += d[at:r[2]]
            at = r[4]
        elif r[2] > row[2] and r[1].isdigit():
            out += d[at:r[2]] + b'\0' + str(int(r[1]) - 1).encode() + b'\0'
            at = r[3]
    return out + d[at:]


def removed(d, exe):
    while True:
        mine = [r for r in games(d)[0] if ours(d, r, exe)]
        if not mine:
            return d
        d = without(d, mine[-1])


def others(d, exe):
    return [d[r[3]:r[4]] for r in games(d)[0] if not ours(d, r, exe)] if d else []


# --- Steam -----------------------------------------------------------------------------------------------------------------------

def folder_of_steam(given):
    if given:
        return os.path.abspath(given)
    import winreg
    for root, key, name in ((winreg.HKEY_CURRENT_USER, r'Software\Valve\Steam', 'SteamPath'),
                            (winreg.HKEY_LOCAL_MACHINE, r'SOFTWARE\WOW6432Node\Valve\Steam', 'InstallPath')):
        try:
            with winreg.OpenKey(root, key) as k:
                p = os.path.abspath(winreg.QueryValueEx(k, name)[0])
                if os.path.isdir(p):
                    return p
        except OSError:
            pass
    return ''


def running():
    """Whether a steam.exe runs, whoever started it."""
    class Entry(ctypes.Structure):
        _fields_ = [('size', ctypes.c_uint32), ('usage', ctypes.c_uint32), ('pid', ctypes.c_uint32), ('heap', ctypes.c_size_t), ('module', ctypes.c_uint32),
                    ('threads', ctypes.c_uint32), ('parent', ctypes.c_uint32), ('priority', ctypes.c_long), ('flags', ctypes.c_uint32), ('exe', ctypes.c_wchar * 260)]
    k = ctypes.WinDLL('kernel32')
    k.CreateToolhelp32Snapshot.restype = ctypes.c_void_p
    snap = ctypes.c_void_p(k.CreateToolhelp32Snapshot(2, 0))
    if snap.value in (None, ctypes.c_void_p(-1).value):
        return True         # not known: better not to write
    e, found = Entry(size=ctypes.sizeof(Entry)), False
    more = k.Process32FirstW(snap, ctypes.byref(e))
    while more and not found:
        found = e.exe.lower() == 'steam.exe'
        more = k.Process32NextW(snap, ctypes.byref(e))
    k.CloseHandle(snap)
    return found


def active():
    """Number of the account that is signed in right now; 0: none, or Steam does not run."""
    import winreg
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r'Software\Valve\Steam\ActiveProcess') as k:
            return int(winreg.QueryValueEx(k, 'ActiveUser')[0])
    except (OSError, ValueError):
        return 0


def account(steam):
    """Folder name of the one account this is about: signed in now, else signed in last, else the only one there is. Empty: not known."""
    has = lambda u: os.path.isdir(os.path.join(steam, 'userdata', u))
    now = str(active())
    if now != '0' and has(now):
        return now
    try:
        with open(os.path.join(steam, 'config', 'loginusers.vdf'), encoding='utf-8', errors='replace') as h:
            for m in re.finditer(r'"(\d{17})"\s*\{([^{}]*)\}', h.read()):
                last = str(int(m[1]) - FIRST_ID)
                if re.search(r'"mostrecent"\s*"1"', m[2], re.I) and has(last):
                    return last
    except OSError:
        pass
    base = os.path.join(steam, 'userdata')
    every = [u for u in (os.listdir(base) if os.path.isdir(base) else []) if u.isdigit() and u != '0' and has(u)]
    return every[0] if len(every) == 1 else ''


def close(steam):
    """Asks Steam to end and waits for it."""
    try:
        subprocess.Popen([os.path.join(steam, 'steam.exe'), '-shutdown'])
    except OSError:
        pass
    end = time.monotonic() + 45
    while running():
        if time.monotonic() > end:
            raise c.UserError('Steam did not close. Close it yourself (menu "Steam", "Exit"), then press the button again.')
        time.sleep(0.5)


def list_file(steam, user):
    return os.path.join(steam, 'userdata', user, 'config', 'shortcuts.vdf')


def load(path):
    try:
        with open(path, 'rb') as h:
            return h.read()
    except FileNotFoundError:
        return b''


def look(steam, exe):
    r = dict(found=bool(steam), running=False, account=False, added=False, here=False, strange=False)
    user = account(steam) if steam else ''
    if not steam:
        return r
    r['running'] = running()
    if not user:
        return r
    r['account'] = True
    try:
        d = load(list_file(steam, user))
        mine = [x for x in games(d)[0] if ours(d, x, exe)] if d else []
        r['added'] = bool(mine)
        r['here'] = any(os.path.normcase(program(d, x)) == os.path.normcase(exe) for x in mine)
    except Strange:
        r['strange'] = True
    return r


def change(steam, a, new):
    was = False
    user = account(steam)           # before Steam ends: it forgets then who was signed in
    if not user:
        raise c.UserError('Nobody has signed in to Steam on this PC yet. Sign in once, then press the button again.')
    if running():
        if not a.close:
            raise c.UserError('Steam is running and would write over the change. Close Steam (menu "Steam", "Exit"), then press the button again.')
        close(steam)
        was = True
    try:
        return dict(put(steam, user, a, new), closed=was, program=os.path.join(steam, 'steam.exe'))
    except c.UserError as e:
        raise c.UserError(str(e) + (' Steam was closed for this: start it again.' if was else ''))


def put(steam, user, a, new):
    path = list_file(steam, user)
    old = load(path)
    try:
        d = new(old)
        if others(old, a.exe) != others(d, a.exe):
            raise Strange()
    except (Strange, ValueError):
        raise c.UserError(STRANGE % path)
    copy = ''
    if d != old:
        if old:
            copy = path + time.strftime('.before_dw5_%Y%m%d_%H%M%S')
            k = 1
            while os.path.exists(copy):
                k += 1
                copy = re.sub(r'(_\d{6})(_\d+)?$', r'\1_%d' % k, copy)
            c.copy(path, copy)
        if running() or load(path) != old:
            raise c.UserError('Steam was started in the meantime. Nothing was changed. Close Steam, then press the button again.')
        c.write_atomic(path, d)
    return dict(changed=d != old, backup=copy)


def main(argv):
    p = argparse.ArgumentParser()
    p.add_argument('what', choices=['status', 'add', 'remove'])
    p.add_argument('--exe', required=True)
    p.add_argument('--close', action='store_true')
    p.add_argument('--steam', default='')
    a = p.parse_args(argv)
    a.exe = os.path.abspath(a.exe)
    steam = folder_of_steam(a.steam)
    if a.what == 'status':
        return look(steam, a.exe)
    if not steam:
        raise c.UserError('Steam was not found on this PC.')
    r = change(steam, a, (lambda d: added(d, a.exe)) if a.what == 'add' else (lambda d: removed(d, a.exe) if d else d))
    return dict(look(steam, a.exe), **r)


if __name__ == '__main__':
    c.run_tool(main)
