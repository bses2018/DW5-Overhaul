"""Checks the player's own game and discs, and puts the English version into the game folder.

  dw5_install.py find   --game FOLDER                              disc images that lie in the game folder
  dw5_install.py check  --game FOLDER --us ISO --xl ISO
  dw5_install.py run    (the same) [--keep-build]
  dw5_install.py remove --game FOLDER                              takes everything of ours out again
  dw5_install.py status --game FOLDER

No file of the game is changed: ours are dinput8.dll beside the program and the folder dw5ude, from which the DLL lets the game read.
What was built stays in dw5ude\\build until everything is ready, so a stopped run goes on where it was, and a game that was
installed before stays playable while an update is built. dw5ude\\install.json says what is installed; its status becomes "ready" last.
"""
import argparse
import glob
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import time

import dw5_common as c
import dw5_mods
import hdlayers

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
PIPELINE = os.environ.get('DW5_PIPELINE') or os.path.join(ROOT, 'pipeline')
SECTOR = 2048
TOP = [c.EXE, '00000000.256', 'DrvMgt.dll', 'SECDRV.SYS', 'OPDATA.lnk', 'Readme.txt']
OPTIONAL_TOP = {'OPDATA.lnk', 'Readme.txt'}
FACTS = {       # the one PC release and the two US discs that the tools know
    'exe': 4754911,
    'files': {'linkdata/LINKDATA.BIN': 2390894592, 'linkdata/LINKDATA.IDX': 34752, 'linkdata/LINKBGM.BIN': 115953664},
    'us': ('Dynasty Warriors 5 (USA)', 'SLUS_211.53', 25632, 503056384),
    'xl': ('Dynasty Warriors 5: Xtreme Legends (USA)', 'SLUS_212.99', 36752, 744654848)}
if os.environ.get('DW5_FACTS'):         # the tests' small stand-ins
    FACTS = json.loads(os.environ['DW5_FACTS'])


def soundfile():
    try:
        import soundfile    # noqa: F401
        return True
    except (ImportError, OSError):
        return False


def payload(name):
    """Our own files, which come ready made: beside the launcher in a release, from the project in development."""
    base = os.environ.get('DW5_PAYLOAD')
    dev = os.path.dirname(ROOT)
    places = [os.path.join(base, name)] if base else [
        os.path.join(ROOT, 'payload', name), os.path.join(dev, 'Overhaul', 'build', 'x86', 'Release', name),
        os.path.join(dev, 'EnglishPatch', 'build', name)]
    return next((p for p in places if os.path.isfile(p)), None)


# --- the discs and the game ------------------------------------------------------------------------------------------------

def iso_root(path):
    """name -> (sector, size) of the root folder. Only a plain image is readable; the usual other kinds are named."""
    with open(path, 'rb') as h:
        head = h.read(16)
        if head[:4] == b'CISO':
            raise c.UserError('This is a compressed CSO image. Turn it into a plain .iso first.')
        if head[:8] == b'MComprHD':
            raise c.UserError('This is a CHD image. Turn it into a plain .iso first.')
        if head[:12] == b'\0' + b'\xff' * 10 + b'\0':
            raise c.UserError('This is a raw .bin image with 2352 bytes a sector. Turn it into a plain .iso first.')
        h.seek(16 * SECTOR)
        d = h.read(SECTOR)
        if len(d) < SECTOR or d[1:6] != b'CD001':
            raise c.UserError('This is not a disc image.')
        lba, size = struct.unpack_from('<I', d, 158)[0], struct.unpack_from('<I', d, 166)[0]
        if not 0 < size <= 1 << 20:
            raise c.UserError('The folder of this disc image is damaged.')
        h.seek(lba * SECTOR)
        b = h.read(size)
        out, o = {}, 0
        while o < len(b):
            n = b[o]
            if not n:
                o = (o // SECTOR + 1) * SECTOR
                continue
            if o + 33 > len(b) or n < 34 or o + 33 + b[o + 32] > len(b):
                raise c.UserError('The folder of this disc image is damaged.')
            out[b[o + 33:o + 33 + b[o + 32]].split(b';')[0].decode('latin1')] = (struct.unpack_from('<I', b, o + 2)[0], struct.unpack_from('<I', b, o + 10)[0])
            o += n
        h.seek(0, 2)
        end = h.tell()
        for name, (at, size) in out.items():
            if at * SECTOR + size > end:
                raise c.UserError('The disc image is cut off: "%s" lies behind its end.' % name)
        return out


def disc_problem(path, which):
    """None when path is the disc the tools know, else what is wrong with it."""
    title, exe, idx, data = FACTS[which]
    if not path:
        return 'Choose the disc image of %s.' % title
    if not os.path.isfile(path):
        return 'There is no such file.'
    try:
        root = iso_root(path)
    except c.UserError as e:
        return str(e)
    except OSError as e:
        return 'The file cannot be read: %s.' % (e.strerror or e)
    if exe in root and root.get('LINKDATA.IDX', (0, 0))[1] == idx and root.get('LINKDATA.BIN', (0, 0))[1] == data:
        return None
    other = 'xl' if which == 'us' else 'us'
    if FACTS[other][1] in root:
        return 'This is %s. Here belongs %s.' % (FACTS[other][0], title)
    boot = next((n for n in root if n[:2] in ('SL', 'SC') and n[4:5] == '_'), None)
    if exe in root:
        return 'This is another edition of %s: its data files have other sizes.' % title
    return 'This is another disc%s. Needed is %s (%s).' % (' (%s)' % boot if boot else '', title, exe)


def which_disc(path):
    return next((w for w in ('us', 'xl') if disc_problem(path, w) is None), None)


def size_of(folder, rel):
    try:
        return os.path.getsize(os.path.join(folder, *rel.split('/')))
    except OSError:
        return None


def game_problem(game):
    if not game:
        return 'Choose the folder of the PC game.'
    if not os.path.isdir(game):
        return 'There is no such folder.'
    if size_of(game, c.EXE) is None:
        return 'There is no "%s" in this folder.' % c.EXE
    if size_of(game, c.EXE) != FACTS['exe']:
        return ('The program file is another version (%s bytes; needed are %s). The patch was made for the original program of the '
                'Taiwan release.' % ('{:,}'.format(size_of(game, c.EXE)), '{:,}'.format(FACTS['exe'])))
    for f in TOP:
        if f not in OPTIONAL_TOP and size_of(game, f) is None:
            return 'The game folder is not complete: %s is missing.' % f
    for rel, n in FACTS['files'].items():
        have = size_of(game, rel)
        if have is None:
            return 'The game folder is not complete: %s is missing.' % rel.replace('/', '\\')
        if have != n:
            return '%s is not the original file (%s bytes; needed are %s).' % (rel.replace('/', '\\'), '{:,}'.format(have), '{:,}'.format(n))
    return None


def our_dll(path):
    with open(path, 'rb') as h:
        return b'dw5ude' in h.read()


def folder_problem(game):
    """Whether our files can go into the game folder."""
    dll = os.path.join(game, 'dinput8.dll')
    if os.path.exists(dll) and not our_dll(dll):
        return 'There is a dinput8.dll of another mod in the game folder. Move it out of there first: both cannot be used together.'
    own = os.path.join(game, c.OWN)
    if os.path.islink(own) or os.path.isjunction(own) or os.path.isfile(own):
        return 'There is something else with the name "%s" in the game folder. Move it out of there first.' % c.OWN
    try:
        with tempfile.TemporaryFile(dir=game):
            pass
    except OSError:
        return 'Windows does not let the launcher write into this folder. Move the game to a folder of your own, for example C:\\Games: the game writes there too when it runs. "Program Files" is not for this.'
    return None


# --- the state of an installation ------------------------------------------------------------------------------------------

def marker(game):
    return os.path.join(game, c.OWN, 'install.json')


def file_key(path):
    s = os.stat(path)
    return [s.st_size, s.st_mtime_ns]


# --- what is built --------------------------------------------------------------------------------------------------------

class Step:
    """One part of the building. files: what of the pipeline it is made of; needs: steps whose results it reads; makes: folders or files
    in the build folder; final: files that go into dw5ude (kept under final\\ until the end)."""

    def __init__(self, id, title, weight, inputs, files, needs, makes, final, commands, missing=None):
        self.__dict__.update(id=id, title=title, weight=weight, inputs=inputs, files=files, needs=needs, makes=makes, final=final,
                             commands=commands, missing=missing)


def steps(a):
    final = lambda *p: os.path.join('final', *p)
    data = os.path.join(a.game, 'linkdata')
    shared = ['dw5fmt.py', 'lzp2.dll', 'xl_exe.py']
    modes = ['modes', 'textures.py', 'letters.py', 'relabel.py'] + shared
    no_sound = None if soundfile() else 'The music of Edit and Destiny Mode is left out: the Python package "soundfile" is missing.'
    return [
        Step('text', 'English text', 8, ['game', 'xl'], ['build_text.py', 'overrides.json', 'officer_names.json'] + shared, [],
             ['entries'], [], [['build_text.py']]),
        Step('pictures', 'Pictures with English words', 40, ['game', 'xl', 'us'],
             ['build_textures.py', 'textures.py', 'letters.py', 'relabel.py', 'title.py', 'disc_art.py'] + shared, ['text'],
             ['entries_tex'], [], [['build_textures.py']]),
        Step('portraits', "Officers' profiles", 5, ['game', 'xl'], ['profiles.py', 'textures.py'] + shared, ['text', 'pictures'],
             ['entries_tex'], [], [['profiles.py']]),
        Step('strings', "The program's own texts", 4, ['game', 'xl'], ['build_exe_text.py', 'exe_english.tsv', 'exe_cells.tsv', 'build_text.py'] + shared,
             [], [], ['dw5english.dat'], [['build_exe_text.py'], ['*move', 'dw5english.dat', final('dw5english.dat')]]),
        Step('modes', 'Edit and Destiny Mode', 60, ['game', 'xl', 'us'], modes, [], ['modes_out'], [r'linkdata\LINKDAT2.BIN', r'linkdata\LINKDAT2.IDX'],
             [['modes/parts_build.py'], ['*mkdir', 'modes_out/files'], ['modes/editor_files.py'], ['modes/keyboard.py', 'modes_out/keyboard.png'],
              ['modes/mode_files.py', 'build', 'pictures', 'styles', 'rest', 'video65', 'video71'],
              ['modes/mode_files.py', 'pack', final('linkdata')]]),
        Step('music', 'Music of Edit and Destiny Mode', 25, ['game', 'xl'], ['modes/bgm.py', 'modes/iso.py'], [], [],
             [r'linkdata\LINKBGM.BIN', r'linkdata\LINKBGM.IDX'], [['modes/bgm.py', a.xl, data, final('linkdata')]], no_sound),
        Step('voices', "Voices of the player's own officers", 5, ['game', 'xl'], ['modes/voices.py', 'modes/iso.py', 'modes/se_bank.py'], [], [],
             [r'linkdata\%s\LINKSE.%s' % (l, e) for l in ('US', 'JP') for e in ('BIN', 'IDX')],
             [['modes/voices.py', a.xl, data, final('linkdata')]]),
        Step('archive', 'The new data file', 60, ['game'], [], ['text', 'pictures', 'portraits'], [], [r'linkdata\LINKDATA.BIN', r'linkdata\LINKDATA.IDX'],
             [['*archive']]),
    ]


def tool_hash(step):
    h = hashlib.sha256(repr(step.commands).encode())
    for name in sorted(step.files):
        p = os.path.join(PIPELINE, name)
        files = sorted(x for x in glob.glob(os.path.join(p, '**', '*'), recursive=True) if os.path.isfile(x) and '__pycache__' not in x) if os.path.isdir(p) else [p]
        for f in files:
            with open(f, 'rb') as g:
                h.update(os.path.relpath(f, PIPELINE).encode() + b'\0' + hashlib.sha256(g.read()).digest())
    return h.hexdigest()


class Run:
    def __init__(self, a):
        self.a = a
        self.game = a.game
        self.own = os.path.join(self.game, c.OWN)
        self.build = os.path.join(self.own, 'build')
        self.state = c.read_json(os.path.join(self.build, 'steps.json'), {})
        self.steps = steps(a)
        self.total = sum(s.weight for s in self.steps) + 6
        self.done = 0
        self.inputs = {'game': [file_key(os.path.join(a.game, *f.split('/'))) for f in [c.EXE] + list(FACTS['files'])],
                       'us': file_key(a.us), 'xl': file_key(a.xl)}

    # -- freshness
    def key(self, s):
        return hashlib.sha256(json.dumps([tool_hash(s), {i: self.inputs[i] for i in s.inputs},
                                          [self.state.get(n, {}).get('id') for n in s.needs]]).encode()).hexdigest()

    def final_at(self, rel):
        """Where a finished file is: still in the build folder, or in dw5ude already."""
        return [os.path.join(self.build, 'final', rel), os.path.join(self.own, rel)]

    def fresh(self, s):
        old = self.state.get(s.id)
        if not old or old.get('key') != self.key(s):
            return False
        for rel, k in old['files'].items():
            path = os.path.join(self.build, rel)
            if not os.path.exists(path) or file_key(path) != k:
                return False
        for rel, k in old['final'].items():
            here, there = self.final_at(rel)
            if os.path.exists(here) and file_key(here) == k:
                continue
            name = os.path.basename(rel)[:-4]
            if name in dw5_mods.ARCHIVES:               # mods are added behind the end of ours
                base, big = dw5_mods.base_index(self.game, name), os.path.join(self.own, 'linkdata', name + '.BIN')
                if os.path.exists(base) and os.path.exists(big) and os.path.getsize(big) >= old['final']['linkdata\\%s.BIN' % name][0] \
                        and file_key(base) == old['final']['linkdata\\%s.IDX' % name]:
                    continue
                return False
            if not os.path.exists(there) or file_key(there) != k:
                return False
        return True

    def remember(self, s):
        files, final = {}, {}
        for m in s.makes:
            p = os.path.join(self.build, m)
            for f in glob.glob(os.path.join(p, '**', '*'), recursive=True) if os.path.isdir(p) else [p]:
                if os.path.isfile(f):
                    files[os.path.relpath(f, self.build)] = file_key(f)
        for rel in s.final:
            p = self.final_at(rel)[0]
            if not os.path.isfile(p):
                raise c.UserError('"%s" did not make %s. The log says why.' % (s.title, rel))
            final[rel] = file_key(p)
        # two steps write into entries_tex: each answers only for the files that were not there before it
        for other in s.needs:
            for f, k in self.state.get(other, {}).get('files', {}).items():
                if files.get(f) == k:
                    del files[f]
                elif f in files:            # this step wrote the other's file anew
                    self.state[other]['files'][f] = files[f]
        self.state[s.id] = {'key': self.key(s), 'files': files, 'final': final, 'id': hashlib.sha256(os.urandom(16)).hexdigest()}
        c.write_json(os.path.join(self.build, 'steps.json'), self.state)

    # -- work
    def show(self, part, text):
        c.progress(round(1000 * (self.done + part) / self.total), 1000, text)

    def command(self, s, args, number):
        if args[0] == '*mkdir':
            os.makedirs(os.path.join(self.build, args[1]), exist_ok=True)
            return
        if args[0] == '*move':
            os.makedirs(os.path.dirname(os.path.join(self.build, args[2])), exist_ok=True)
            os.replace(os.path.join(self.build, args[1]), os.path.join(self.build, args[2]))
            return
        if args[0] == '*archive':
            return self.archive(s)
        env = dict(os.environ, DW5_GAME=self.a.game, DW5_XL_ISO=self.a.xl, DW5_US_ISO=self.a.us, DW5_OUT=self.build, PYTHONUTF8='1',
                   PYTHONUNBUFFERED='1', PYTHONDONTWRITEBYTECODE='1')
        flags = (subprocess.CREATE_NO_WINDOW | subprocess.BELOW_NORMAL_PRIORITY_CLASS) if os.name == 'nt' else 0
        p = subprocess.Popen([sys.executable, '-X', 'utf8', '-s', '-B', '-u', os.path.join(PIPELINE, *args[0].split('/'))] + args[1:], cwd=self.build, env=env,
                             stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, creationflags=flags)
        lines = []

        def read():
            for line in p.stdout:
                text = line.decode('utf-8', 'replace').rstrip()
                lines.append(text)
                c.log(text[:400])
        t = threading.Thread(target=read, daemon=True)
        t.start()
        start = time.monotonic()
        while p.poll() is None:
            try:
                c.check_cancel()
            except c.Cancelled:         # with everything it started
                subprocess.run(['taskkill', '/F', '/T', '/PID', str(p.pid)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                               creationflags=flags)
                p.wait()
                t.join(5)
                p.stdout.close()
                raise
            # how far a tool is it does not say: the bar moves with the usual time and stops short of the end
            part = min(0.95, (time.monotonic() - start) / s.weight)
            self.show(s.weight * (number + part) / len(s.commands), s.title)
            time.sleep(0.1)
        t.join(5)
        p.stdout.close()
        if p.returncode:
            why = next((x for x in reversed(lines) if x.strip()), 'it said nothing')
            raise c.UserError('"%s" failed: %s' % (s.title, why[:300]))

    def archive(self, s):
        """The original data file with the new entries behind its end, and the index that leads to them."""
        src = os.path.join(self.a.game, 'linkdata', 'LINKDATA.BIN')
        with open(src[:-3] + 'IDX', 'rb') as h:
            idx = bytearray(h.read())
        size, total = os.path.getsize(src), struct.unpack_from('<I', idx, 8)[0]
        if size != total * SECTOR:
            raise c.UserError("The game's data file and its index do not belong together.")
        built = {}
        for d in ('entries', 'entries_tex'):        # the second has the text of the first as well
            for p in glob.glob(os.path.join(self.build, d, '*.bin')):
                built[int(os.path.basename(p)[:4])] = p
        if not built:
            raise c.UserError('There is nothing to put into the data file.')
        folder = os.path.join(self.build, 'final', 'linkdata')
        os.makedirs(folder, exist_ok=True)
        out = os.path.join(folder, 'LINKDATA.BIN')
        done, whole = [0], size + sum(os.path.getsize(p) for p in built.values())

        def on(n):
            done[0] += n
            self.show(s.weight * done[0] / whole, s.title)
        c.copy(src, out, on)
        os.chmod(out, 0o666)
        with open(out, 'r+b') as h:                 # a new file of our own: no other name leads to it
            h.seek(size)
            for i, p in sorted(built.items()):
                c.check_cancel()
                with open(p, 'rb') as g:
                    d = g.read()
                n = -(-len(d) // SECTOR)
                h.write(d.ljust(n * SECTOR, b'\0'))
                struct.pack_into('<4I', idx, 16 + 16 * i, total, n, len(d), 0)
                total += n
                on(len(d))
        struct.pack_into('<I', idx, 8, total)
        c.write_atomic(os.path.join(folder, 'LINKDATA.IDX'), bytes(idx))
        with open(out, 'rb') as h:                  # read back what was added
            for i, p in built.items():
                sector, _, n, _ = struct.unpack_from('<4I', idx, 16 + 16 * i)
                h.seek(sector * SECTOR)
                with open(p, 'rb') as g:
                    if h.read(n) != g.read():
                        raise c.UserError('The new data file was not written correctly (entry %d). Check the drive.' % i)

    def clear(self, s):
        """Room for a step's new results; some of the tools write into a file that exists."""
        old = self.state.pop(s.id, None)
        if old:
            c.write_json(os.path.join(self.build, 'steps.json'), self.state)
        for rel in s.final:
            p = self.final_at(rel)[0]
            if os.path.exists(p):
                os.remove(p)
        if s.id in ('text', 'modes'):
            for m in s.makes:
                shutil.rmtree(os.path.join(self.build, m), ignore_errors=True)
        if s.id == 'pictures':
            shutil.rmtree(os.path.join(self.build, 'entries_tex'), ignore_errors=True)

    def place(self, skipped):
        """The built files go to where the DLL looks for them, and the DLL itself last."""
        c.need_closed(self.game)
        c.write_json(marker(self.game), self.info('placing', skipped))
        final = {rel: k for s in self.steps if s.id in self.state and s.id not in skipped for rel, k in self.state[s.id]['final'].items()}
        for n, rel in enumerate(final):
            here, there = self.final_at(rel)
            if os.path.exists(here):
                os.makedirs(os.path.dirname(there), exist_ok=True)
                name = os.path.basename(rel)[:-4]
                if rel.endswith('.IDX') and name in dw5_mods.ARCHIVES:
                    base = dw5_mods.base_index(self.game, name)
                    with open(here, 'rb') as h:
                        c.write_atomic(base, h.read())
                    shutil.copystat(here, base)
                    dw5_mods.forget(self.game, name)      # what mods had added goes with the old file
                os.replace(here, there)
            self.show(5 * n / len(final), 'Putting the game together')
        for name, folder in (('dw5script.dat', self.own), ('dinput8.dll', self.game)):
            p = payload(name)
            if p:
                c.place(p, os.path.join(folder, name), link=False)     # a copy: the player's file must not follow ours
            elif name == 'dinput8.dll':
                raise c.UserError("The launcher's own file dinput8.dll is missing. Unpack the release again; antivirus software may have removed it.")
        c.log('%d files in %s. The files of the game are as they were.' % (len(final), c.OWN))

    def info(self, status, skipped, **kw):
        return dict(status=status, game=self.a.game, us=self.a.us, xl=self.a.xl, skipped=skipped, version=1, time=int(time.time()), **kw)

    def run(self):
        os.makedirs(self.build, exist_ok=True)
        c.need_closed(self.game)
        before = c.read_json(marker(self.game), {})
        if before.get('status') != 'ready':
            c.write_json(marker(self.game), self.info('building', {}))
        skipped = {}
        for s in self.steps:
            c.check_cancel()
            if s.missing:
                skipped[s.id] = s.missing
                c.log(s.missing)
            elif self.fresh(s):
                c.log('%s: already there.' % s.title)
            else:
                c.log('%s ...' % s.title)
                self.clear(s)
                for i, args in enumerate(s.commands):
                    self.command(s, args, i)
                self.remember(s)
            self.done += s.weight
            self.show(0, s.title)
        c.check_cancel()
        self.place(skipped)
        for kind in hdlayers.KINDS:
            hdlayers.reconcile(self.game, kind)
        dw5_mods.apply(self.game)
        if not self.a.keep_build:
            shutil.rmtree(self.build, ignore_errors=True)
        c.write_json(marker(self.game), self.info('ready', skipped))
        c.progress(1000, 1000, 'Ready')
        return {'skipped': skipped}


def space(a):
    """Bytes an installation needs, and what is free there."""
    need = 12 * FACTS['files']['linkdata/LINKDATA.BIN'] // 10           # the new data file
    need += 1_600_000_000 if FACTS['exe'] == 4754911 else 0             # built parts, on the way and in the game
    return need, c.free_space(a.game)


def remove(game):
    """The game as it was before. Saves are somewhere else and stay."""
    c.need_closed(game)
    own = os.path.join(game, c.OWN)
    if not os.path.exists(marker(game)):
        raise c.UserError('This launcher has installed nothing in this folder.')
    if os.path.islink(own) or os.path.isjunction(own):
        raise c.UserError('"%s" leads to another place and is left alone.' % own)
    dll = os.path.join(game, 'dinput8.dll')
    if os.path.exists(dll) and our_dll(dll):    # first: without it the game is the original one, whatever happens to the rest
        os.remove(dll)
    c.progress(1, 2, 'Deleting what was made')
    names = [n for n in os.listdir(own) if n != 'install.json'] + ['install.json']     # last: until then it can be started again
    for n in names:
        p = os.path.join(own, n)
        if os.path.isdir(p) and not os.path.islink(p) and not os.path.isjunction(p):
            shutil.rmtree(p)
        elif os.path.isjunction(p):
            os.rmdir(p)
        else:
            os.remove(p)
    os.rmdir(own)
    return {'removed': True}


def check(a):
    rows, g = [], game_problem(a.game)
    rows.append(dict(id='game', ok=not g, text=g or 'The original PC game.'))
    for w in ('us', 'xl'):
        p = disc_problem(getattr(a, w), w)
        rows.append(dict(id=w, ok=not p, text=p or FACTS[w][0] + '.'))
    if not g:
        t = folder_problem(a.game)
        have = c.read_json(marker(a.game), {}).get('status')
        rows.append(dict(id='target', ok=not t, text=t or {None: 'The English version goes into its folder "%s". No file of the game is changed.' % c.OWN,
                                                           'ready': 'The English version is installed; it will be brought up to date.'}.get(have, 'A run was stopped here; it will go on.')))
        need, free = space(a)
        rows.append(dict(id='space', ok=free > need, text='%s needed at most, %s free.' % (c.size_text(need), c.size_text(free))))
    if not payload('dinput8.dll'):
        rows.append(dict(id='files', ok=False, text="The launcher's own file dinput8.dll is missing. Unpack the release again; antivirus software may have removed it."))
    left_out = {s.id: s.missing for s in steps(a) if s.missing}
    return {'rows': rows, 'ok': all(r['ok'] for r in rows), 'left_out': left_out}


def find(a):
    out = {}
    for p in sorted(glob.glob(os.path.join(glob.escape(a.game), '*.iso'))):
        w = which_disc(p)
        if w:
            out.setdefault(w, p)
    return {'us': out.get('us', ''), 'xl': out.get('xl', '')}


def main(argv):
    p = argparse.ArgumentParser()
    p.add_argument('what', choices=['find', 'check', 'run', 'remove', 'status'])
    for n in ('game', 'us', 'xl'):
        p.add_argument('--' + n, default='')
    p.add_argument('--keep-build', action='store_true')
    a = p.parse_args(argv)
    for n in ('game', 'us', 'xl'):
        if getattr(a, n):
            setattr(a, n, os.path.abspath(getattr(a, n)))
    if a.what == 'find':
        return find(a)
    if a.what == 'status':
        return {'install': c.read_json(marker(a.game), {})}
    if a.what == 'remove':
        return remove(c.game_folder(a.game))
    r = check(a)
    if a.what == 'check':
        return r
    bad = [x['text'] for x in r['rows'] if not x['ok']]
    if bad:
        raise c.UserError(bad[0])
    return Run(a).run()


if __name__ == '__main__':
    c.run_tool(main)
