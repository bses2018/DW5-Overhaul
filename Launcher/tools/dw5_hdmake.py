"""Makes the HD pack on the player's own PC, from their own game and discs.

  dw5_hdmake.py status  --game FOLDER [--port FOLDER]      what is made, what is left, how long it will take
  dw5_hdmake.py prepare --game FOLDER [--port FOLDER]      checks the PC, counts the pictures, measures card and processor
  dw5_hdmake.py run     --game FOLDER [--port FOLDER] --choose a,b,...      makes what is missing of these categories
  dw5_hdmake.py show | hide | delete --game FOLDER         the pictures into the game, out of it, or away altogether

Everything lies in <game>\\dw5ude\\hdmake: hd (redrawn words and portraits), hd_pack, hd_empires, and the work. hdlayers.py puts second
names of the finished pictures into the game. control.json there is written by the launcher while this runs: {"level", "pause"}.
The work itself is done by pipeline\\hd_*.py; what they say is counted here into one bar and the time that is left."""
import argparse
import ctypes
import json
import os
import shutil
import subprocess
import sys
import threading
import time
import zlib

import dw5_common as c
import dw5_install
import dw5_mods
import hdlayers

VERSION = 3
GOOD, SOFT = 'realesrgan-x4plus', 'realesr-animevideov3'
# (id, [(maker, groups)]): what is drawn anew comes before what is only enlarged, and what is seen most before the rest
CATEGORIES = [('menus', [('labels', ['labels']), ('world', ['menus', 'paintings'])]),
              ('portraits', [('small portraits', ['small portraits']), ('world', ['portraits', 'cards'])]),
              ('destiny', [('destiny', ['destiny']), ('world', ['modes'])]),
              ('characters', [('world', ['officers', 'soldiers', 'horses', 'weapons', 'created'])]),
              ('stages', [('world', ['stages', 'effects', 'maps'])]),
              ('films', [('world', ['films'])]),
              ('empires', [('empires', ['stages', 'people', 'menus', 'modes', 'pictures', 'films'])])]
NAMES = {'menus': 'Menus and words', 'portraits': 'Portraits and cards', 'destiny': 'Destiny and Edit Mode', 'characters': 'Characters', 'stages': 'Stages',
         'films': 'Moving backgrounds', 'empires': 'Empires'}
SCRIPTS = {'labels': 'hd_labels.py', 'small portraits': 'hd_portraits.py', 'destiny': 'modes/hd_modes.py', 'world': 'hd_world.py', 'empires': 'hd_empires.py'}
# What the processor has to do besides the card, in seconds of one core of the PC it was measured on, on which bench() takes BENCH seconds.
BENCH = .6
WORK = {'labels': 1490, 'small portraits': 100, 'destiny': 250}
MEGAPIXEL = {**dict.fromkeys(('officers', 'soldiers', 'created', 'horses', 'weapons', 'people'), 2.4), 'stages': 1.8}   # of the card; the others 1.2
SHARES = {'labels': {'letters': .33, 'collect': .09, 'lay': .45, 'outline': .13}, 'small portraits': {'lay': 1}, 'destiny': {'letters': .35, 'lay': .65}}
NEEDED_MEMORY = 1.9e9


def home(game):
    return os.path.join(game, c.OWN, 'hdmake')


def upscaler():
    places = [os.environ.get('DW5_UPSCALER', ''), os.path.join(dw5_install.ROOT, 'upscaler', 'realesrgan-ncnn-vulkan.exe'),
              os.path.join(os.path.dirname(dw5_install.ROOT), 'work', 'release', 'dl', 'realesrgan_x', 'realesrgan-ncnn-vulkan.exe')]
    p = next((p for p in places if p and os.path.isfile(p)), None)
    if not p:
        raise c.UserError('The upscaler (folder "upscaler" beside the launcher) is missing. Unpack the release again; antivirus software may have removed it.')
    return p


# --- the graphics card ------------------------------------------------------------------------------------------------------

def cards():
    """[(name, kind, bytes of its own memory)] of everything that Vulkan knows; None without Vulkan."""
    try:
        v = ctypes.WinDLL('vulkan-1.dll')
    except OSError:
        return None

    class Info(ctypes.Structure):
        _fields_ = [('type', ctypes.c_uint32), ('next', ctypes.c_void_p), ('flags', ctypes.c_uint32), ('app', ctypes.c_void_p), ('layers', ctypes.c_uint32),
                    ('layer', ctypes.c_void_p), ('extensions', ctypes.c_uint32), ('extension', ctypes.c_void_p)]
    inst, n = ctypes.c_void_p(), ctypes.c_uint32()
    v.vkEnumeratePhysicalDevices.argtypes = [ctypes.c_void_p] * 3
    v.vkGetPhysicalDeviceProperties.argtypes = v.vkGetPhysicalDeviceMemoryProperties.argtypes = [ctypes.c_void_p] * 2
    v.vkDestroyInstance.argtypes = [ctypes.c_void_p] * 2
    if v.vkCreateInstance(ctypes.byref(Info(type=1)), None, ctypes.byref(inst)):
        return None
    out = []
    try:
        if v.vkEnumeratePhysicalDevices(inst, ctypes.byref(n), None) or not n.value:
            return []
        devices = (ctypes.c_void_p * n.value)()
        v.vkEnumeratePhysicalDevices(inst, ctypes.byref(n), devices)
        for d in devices[:n.value]:
            p, m = ctypes.create_string_buffer(4096), ctypes.create_string_buffer(4096)
            v.vkGetPhysicalDeviceProperties(d, p)
            v.vkGetPhysicalDeviceMemoryProperties(d, m)
            word = lambda b, o: int.from_bytes(b.raw[o:o + 4], 'little')
            # VkPhysicalDeviceProperties: four numbers, deviceType, name[256]. Memory: count, 32 types of 8 bytes, count, heaps of 16
            heaps = [(int.from_bytes(m.raw[264 + 16 * i:272 + 16 * i], 'little'), word(m, 272 + 16 * i)) for i in range(word(m, 260))]
            out.append((p.raw[20:276].split(b'\0')[0].decode('utf-8', 'replace'), word(p, 16), max([s for s, f in heaps if f & 1] or [0])))
    finally:
        v.vkDestroyInstance(inst, None)
    return out


def card():
    """The one that the upscaler takes: a graphics card before what is built into the processor."""
    every = cards()
    if os.environ.get('DW5_CARD'):              # tests
        every = json.loads(os.environ['DW5_CARD'])
    if every is None:
        raise c.UserError('Vulkan is missing. It comes with the driver of the graphics card: install the newest driver from NVIDIA, AMD or Intel.')
    real = [x for x in every if x[1] != 4]      # 4: only the processor
    if not real:
        raise c.UserError('No graphics card with Vulkan was found. Install the newest driver from NVIDIA, AMD or Intel.')
    return min(real, key=lambda x: ({2: 0, 1: 1}.get(x[1], 2), -x[2]))


def picture(path, w, h, seed=0):
    """Even fields of colour with soft light over them: noise would be changed by the model, and same() could not judge it."""
    import numpy as np
    from PIL import Image
    fields = np.random.default_rng(seed).integers(50, 206, (h // 48 + 1, w // 48 + 1, 3)).repeat(48, 0).repeat(48, 1)[:h, :w]
    light = np.linspace(-30, 30, w)[None, :, None] + np.linspace(-15, 15, h)[:, None, None]
    Image.fromarray((fields + light).clip(0, 255).astype(np.uint8)).save(path)


def same(path, big):
    """Whether big is path four times as large, and not black or torn as from a card that cannot do it."""
    import numpy as np
    from PIL import Image
    with Image.open(path) as a, Image.open(big) as b:
        if b.size != (a.width * 4, a.height * 4):
            return False
        d = np.asarray(a.convert('RGB'), np.float32) - np.asarray(b.convert('RGB').resize(a.size, Image.BOX), np.float32)
        return float(np.abs(d).mean()) < 24


def words(said):
    """What the upscaler said, for a player."""
    s = ' / '.join(said)
    if 'vkAllocate' in s or 'vkQueueSubmit' in s or 'vkWaitForFences' in s or 'out of memory' in s.lower():
        return 'The graphics card ran out of memory or was reset, even with small pieces. Close other programs that use it, install the newest driver, and go on.'
    if 'invalid gpu' in s or 'vkCreateInstance' in s or 'vkEnumerate' in s or 'no vulkan' in s.lower():
        return 'The upscaler finds no usable graphics card. Install the newest driver from NVIDIA, AMD or Intel.'
    return 'The upscaler stopped with an error%s. Install the newest driver of the graphics card; antivirus software may also stop it.' % (': ' + s[-200:] if s else '')


def enlarge_once(tool, src, out, model, tile, jobs='2:2:2'):
    """(seconds, last words, whether every picture is right)"""
    for n in os.listdir(out):
        os.remove(os.path.join(out, n))
    t = time.monotonic()
    try:
        p = subprocess.Popen([tool, '-i', src, '-o', out, '-n', model, '-s', '4', '-j', jobs, '-t', str(tile)], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                             stderr=subprocess.PIPE, creationflags=subprocess.CREATE_NO_WINDOW)
    except OSError as e:
        raise c.UserError('The upscaler could not be started (%s). Antivirus software may have stopped it.' % (e.strerror or e))
    said = []
    th = threading.Thread(target=lambda: said.extend(x.decode('utf-8', 'replace').strip() for x in p.stderr), daemon=True)
    th.start()
    while p.poll() is None:
        try:
            c.check_cancel()
        except c.Cancelled:
            kill(p)
            raise
        time.sleep(.02)
    t = time.monotonic() - t
    th.join(5)
    p.stderr.close()
    said = [s for s in said if s and not s.endswith('%')]
    fine = not p.returncode and not any('failed' in s for s in said) and all(
        os.path.exists(os.path.join(out, n)) and same(os.path.join(src, n), os.path.join(out, n)) for n in os.listdir(src))
    return t, said[-6:], fine


def kill(p):
    subprocess.run(['taskkill', '/F', '/T', '/PID', str(p.pid)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=subprocess.CREATE_NO_WINDOW)
    p.wait()


def bench():
    """Seconds for a fixed piece of the kind of work that the processor has: the best of three."""
    import numpy as np
    from PIL import Image
    a = np.random.default_rng(5).integers(0, 256, (768, 768, 4), dtype=np.uint8)
    best = 1e9
    for _ in range(3):
        t = time.perf_counter()
        for _ in range(4):
            b = np.asarray(Image.fromarray(a).resize((1536, 1536), Image.LANCZOS)).astype(np.float32)
            (b[..., :3] * b[..., 3:] / 255).mean((0, 1))
            zlib.compress(a.tobytes()[:1 << 19], 6)
        best = min(best, time.perf_counter() - t)
    return best


def measure(at, tool, what):
    """Megapixels a second of both models, found with a few pictures: more of them until it takes some seconds. The size of the pieces
    (tile; 0: the upscaler chooses by the free memory) is made smaller until the pictures come out right."""
    folder = os.path.join(at, 'probe')
    shutil.rmtree(folder, ignore_errors=True)
    src, out = os.path.join(folder, 'in'), os.path.join(folder, 'out')
    os.makedirs(src), os.makedirs(out)
    memory = what[2]
    tiles = [0, 128, 64, 32] if memory >= 3e9 else [128, 64, 32] if memory >= NEEDED_MEMORY else [64, 32]
    try:
        picture(os.path.join(src, 'a.png'), 48, 48)
        for i, tile in enumerate(tiles):
            c.progress(0, 0, 'Measuring the graphics card: %s' % what[0])
            begin, said, fine = enlarge_once(tool, src, out, GOOD, tile)
            if fine:
                break
        else:
            raise c.UserError(words(said))
        rates = {}
        for model in (GOOD, SOFT):
            if model == SOFT:
                for n in os.listdir(src):
                    os.remove(os.path.join(src, n))
                picture(os.path.join(src, 'a.png'), 48, 48)
                begin, said, fine = enlarge_once(tool, src, out, model, tile)
            count, seconds, mp = 1, 0, 0
            while seconds < float(os.environ.get('DW5_PROBE_SECONDS', 3)) and count <= 64:
                for n in range(count):
                    picture(os.path.join(src, 'b%d.png' % n), 272, 272, n)
                t, said, fine = enlarge_once(tool, src, out, model, tile)
                if not fine:
                    smaller = [x for x in tiles if x and (x < tile or not tile)]
                    if not smaller:
                        raise c.UserError(words(said))
                    tile = smaller[0]
                    continue
                seconds, mp = max(t - begin, .01), count * 272 * 272 / 1e6
                count *= 4
            rates[model] = mp / seconds
    finally:
        shutil.rmtree(folder, ignore_errors=True)
    at_once = 2 if memory >= 5.5e9 else 1
    c.write_json(os.path.join(at, 'card.json'), {'tile': tile, 'at_once': at_once, 'name': what[0], 'memory': what[2], 'rates': rates, 'bench': bench()})


# --- where things are ---------------------------------------------------------------------------------------------------------

class Maker:
    def __init__(self, game, port=''):
        self.game, self.at = game, home(game)
        have = c.read_json(dw5_install.marker(game), {})
        if have.get('status') != 'ready':
            raise c.UserError('The English game in %s is not ready. Install it first.' % game)
        self.paths = {k: have.get(k, '') for k in ('game', 'us', 'xl')}
        files = os.path.join(port, 'dw5e-data', 'game', 'files') if port else ''
        self.empires = files if files and all(os.path.isfile(os.path.join(files, n + e)) for n in ('LINKDATA', 'LINKDAT2') for e in ('.BIN', '.IDX')) else ''
        base = os.path.dirname(dw5_mods.base_index(game, 'LINKDATA'))
        self.index = base if os.path.isfile(os.path.join(base, 'LINKDATA.IDX')) else ''
        self.state = c.read_json(os.path.join(self.at, 'make.json'), {})

    def save(self, **kw):
        self.state.update(kw)
        c.write_json(os.path.join(self.at, 'make.json'), self.state)

    def check_paths(self):
        why = dw5_install.game_problem(self.paths['game'])
        if why:
            raise c.UserError('The original game is needed, from which this one was installed (%s). %s' % (self.paths['game'], why))
        for w in ('us', 'xl'):
            why = dw5_install.disc_problem(self.paths[w], w)
            if why:
                raise c.UserError('The disc image of %s is needed (%s). %s' % (dw5_install.FACTS[w][0], self.paths[w], why))

    def index_of(self, name):
        own = os.path.join(self.index, name + '.IDX')
        with open(own if self.index and os.path.isfile(own) else os.path.join(c.data(self.game), 'linkdata', name + '.IDX'), 'rb') as h:
            return h.read()

    def key(self):
        """Changes with what the installation built into the game, not with its mods. Looked at anew only after an installation."""
        when = os.stat(dw5_install.marker(self.game)).st_mtime_ns
        if self.state.get('key_of') != when:
            crc = zlib.crc32(self.index_of('LINKDATA') + self.index_of('LINKDAT2'))
            for _, d in self.built():
                crc = zlib.crc32(d, crc)
            self.state.update(key='%d %08x' % (VERSION, crc), key_of=when)
            if os.path.isdir(self.at):
                self.save()
        return self.state['key']

    def built(self):
        """(number, data) of the entries behind the end of what the original has."""
        idx = self.index_of('LINKDATA')
        word = lambda i, n: int.from_bytes(idx[16 + 16 * i + 4 * n:20 + 16 * i + 4 * n], 'little')
        with open(os.path.join(self.paths['game'], 'linkdata', 'LINKDATA.IDX'), 'rb') as h:
            end = int.from_bytes(h.read(12)[8:], 'little')
        with open(os.path.join(c.data(self.game), 'linkdata', 'LINKDATA.BIN'), 'rb') as h:
            for i in range((len(idx) - 16) // 16):
                if word(i, 0) >= end and word(i, 2):
                    h.seek(word(i, 0) * 2048)
                    yield i, h.read(word(i, 2))

    def env(self):
        e = dict(os.environ, DW5_GAME=self.paths['game'], DW5_XL_ISO=self.paths['xl'], DW5_US_ISO=self.paths['us'], DW5_OUT=os.path.join(self.at, 'parts'), DW5_HD=self.at,
                 DW5_HD_CONTROL=os.path.join(self.at, 'control.json'), DW5_HD_JSON='1', DW5_HD_INDEX=self.index, DW5_HD_KEY=self.key(), PYTHONUTF8='1',
                 PYTHONUNBUFFERED='1', PYTHONDONTWRITEBYTECODE='1')
        for k in ('DW5_HD_OUT', 'DW5_HD_EMPIRES'):       # names for trials from the command line
            e.pop(k, None)
        same = os.path.join(dw5_install.ROOT, '..', 'Empires', 'port', 'rexglue-sdk', 'src', 'graphics', 'd3d12', 'dw5_hd_same.inc')
        if not os.path.isdir(os.path.join(dw5_install.ROOT, 'empires')) and os.path.isfile(same):       # not a release
            e['DW5_HD_SAME'] = same
        return e

    def parts(self):
        """The entries that the installation built, taken out of the installed game again: the pictures are named after exactly these."""
        folder = os.path.join(self.at, 'parts', 'entries_tex')
        if c.read_json(os.path.join(self.at, 'parts', 'from.json')) == self.key() and os.path.isdir(folder):
            return
        shutil.rmtree(os.path.join(self.at, 'parts'), ignore_errors=True)
        os.makedirs(folder)
        n = 0
        for i, d in self.built():
            with open(os.path.join(folder, '%04d.bin' % i), 'wb') as t:
                t.write(d)
            n += 1
        if not n:
            raise c.UserError('The installed game has no English pictures. Install it again.')
        c.write_json(os.path.join(self.at, 'parts', 'from.json'), self.key())

    def call(self, script, args, on):
        """One of the makers. on: is given each of its messages. Stops with it."""
        p = subprocess.Popen([sys.executable, '-X', 'utf8', '-s', '-B', '-u', os.path.join(dw5_install.PIPELINE, *script.split('/'))] + args, cwd=os.path.join(self.at, 'parts'),
                             env=self.env(), stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                             creationflags=subprocess.CREATE_NO_WINDOW | subprocess.BELOW_NORMAL_PRIORITY_CLASS)
        last, state, lock = [''], [{}], threading.Lock()

        def read():
            for line in p.stdout:
                s = line.decode('utf-8', 'replace').rstrip()
                if s.startswith('@{'):
                    with lock:
                        m = json.loads(s[1:])
                        if m.get('state') in ('broken', 'full'):
                            state[0] = m
                        on(m)
                elif s.strip():
                    last[0] = s
                    c.log(s[:400])
        t = threading.Thread(target=read, daemon=True)
        t.start()
        try:
            while p.poll() is None:
                c.check_cancel()
                with lock:
                    on(None)
                time.sleep(.25)
        except c.Cancelled:
            kill(p)
            t.join(5)
            p.stdout.close()
            raise
        t.join(10)
        p.stdout.close()
        if state[0].get('state') == 'full':
            raise c.UserError('The drive is nearly full (%s free). Make room and press Continue: what is finished stays.' % c.size_text(state[0]['free']))
        if state[0].get('state') == 'broken':
            raise c.UserError(words([state[0]['text']]))
        return p.returncode, last[0]

    # -- what there is
    def count(self):
        d = c.read_json(os.path.join(self.at, 'count.json'), {})
        return d if d.get('key') and d['key'][2] == self.key() else None

    def names(self, file):
        try:
            with open(os.path.join(self.at, file)) as h:
                return set(h.read().split())
        except OSError:
            return set()

    def made(self):
        return {k: {f[:-4] for f in hdlayers.names(os.path.join(self.at, k))} for k in ('hd', 'hd_pack', 'hd_empires')}

    def jobs(self):
        """[Job] in the order in which they are done."""
        count, made, card_ = self.count(), self.made(), c.read_json(os.path.join(self.at, 'card.json'), {})
        gone, by = self.names('skipped.txt') | self.names('failed.txt'), {}
        for n, (g, mp, size) in count['pictures'].items():
            by.setdefault(g, []).append((n, mp, size))
        out = []
        for cat, makers in CATEGORIES:
            for maker, groups in makers:
                for g in groups:
                    every = by.get('empires ' + g if maker == 'empires' else g, [])
                    have = made['hd_empires' if maker == 'empires' else 'hd_pack' if maker == 'world' else 'hd']
                    if every:
                        out.append(Job(cat, maker, g, every, [x for x in every if x[0] not in have and x[0] not in gone], card_))
        return out


class Job:
    """One group of pictures: how much of it is left, for the card (megapixels) and for the processor (seconds here)."""

    def __init__(self, cat, maker, group, every, left, card_):
        self.cat, self.maker, self.group, self.count, self.left = cat, maker, group, len(every), len(left)
        self.bytes, self.bytes_left = sum(x[2] for x in every), sum(x[2] for x in left)
        whole = maker in WORK                                           # these are made all together, whatever is there
        self.mp = {GOOD: sum(x[1] for x in left)}
        if maker == 'small portraits':
            self.mp[SOFT] = self.mp[GOOD]
        self.rates, slow = card_.get('rates') or {}, card_.get('bench', BENCH) / BENCH
        self.cpu = (WORK[maker] if whole and left else sum(self.mp.values()) * MEGAPIXEL.get(group, 1.2)) * slow
        self.done = {m: 0 for m in self.mp}
        self.part = 0                                                   # of the processor's work

    def seconds(self, rates=None, cpu=1.0):
        """None: not measured."""
        r = rates or self.rates
        if not r:
            return None
        return sum(max(0, self.mp[m] - self.done[m]) / r[m] for m in self.mp) + self.cpu * (1 - self.part) * cpu


def parallel(level, whole=False):
    """How much faster than one core several are; about what hd_run.workers() gives them, for they wait for each other."""
    cores = os.cpu_count() or 4
    n = max(1, min({'low': cores // 6, 'normal': cores // 3, 'high': cores * 3 // 4}[level], {'low': 2, 'normal': 4, 'high': 8}[level]))
    return max(1, (min(n, 1 if level == 'low' else 3) if whole else n) * .75)


LEVELS = ('low', 'normal', 'high')


def level_of(at):
    v = c.read_json(os.path.join(at, 'control.json'), {}).get('level')
    return v if v in LEVELS else 'normal'


def estimate(jobs, level):
    if any(j.seconds() is None for j in jobs):
        return None
    t = sum(j.seconds(None, 1 / parallel(level, j.maker in WORK)) for j in jobs if j.left)
    return t * (1.25 if level == 'low' else 1)


# --- questions and answers ------------------------------------------------------------------------------------------------------

def status(game, port=''):
    out = {'ready': False, 'counted': False, 'upscaler': True, 'made': 0, 'bytes': 0, 'waiting': False}
    try:
        upscaler()
    except c.UserError:
        out['upscaler'] = False
    m = Maker(game, port)
    have = {k: hdlayers.names(os.path.join(m.at, k)) for k in ('hd', 'hd_pack', 'hd_empires')}
    out['made'] = sum(map(len, have.values()))
    for k in have:
        if have[k]:
            with os.scandir(os.path.join(m.at, k)) as d:
                out['bytes'] += sum(f.stat().st_size for f in d if f.name.lower() in have[k])
    out['shown'] = not hdlayers.hidden(game)
    out['waiting'] = bool(m.state.get('waiting')) and out['shown']
    out['active'] = bool(m.state.get('active'))
    out['chosen'] = m.state.get('chosen')
    out['level'] = level_of(m.at)
    out['empires'] = bool(m.empires)
    out['free'] = c.free_space(game)
    count, card_ = m.count(), c.read_json(os.path.join(m.at, 'card.json'), {})
    out['changed'] = bool(m.state.get('counted')) and not count             # another build of the game since then
    out['card'] = card_.get('name', '')
    if not count:
        return out
    out['counted'] = True
    if m.empires and count.get('empires') is None:                          # Empires came later
        out['changed'] = True
    jobs, failed, out['categories'] = m.jobs(), m.names('failed.txt'), []
    link = c.can_link(os.path.join(game, c.EXE), game)
    for cat, _ in CATEGORIES:
        mine = [j for j in jobs if j.cat == cat]
        if not mine:
            continue
        ids = {(('empires ' + j.group) if j.maker == 'empires' else j.group) for j in mine}
        lost = sum(1 for n in failed if count['pictures'].get(n, [''])[0] in ids)
        out['categories'].append({'id': cat, 'name': NAMES[cat], 'count': sum(j.count for j in mine), 'left': sum(j.left for j in mine), 'bytes': sum(j.bytes for j in mine),
                                  'bytes_left': sum(j.bytes_left for j in mine) * (1 if link else 2), 'failed': lost,
                                  'seconds': {l: estimate(mine, l) for l in LEVELS}})
    out['ready'] = bool(card_.get('rates'))
    out['work'] = work_space(jobs)
    return out


def work_space(jobs):
    """Besides the finished pictures: the enlarged ones on their way, and those kept for the redrawn words until these are done."""
    return int(3e9 + 2e9 * any(j.left and j.maker in WORK for j in jobs))


def prepare(game, port):
    tool, m = upscaler(), Maker(game, port)
    c.progress(0, 100, 'Checking the game, the discs and the graphics card')
    m.check_paths()
    what = card()
    c.log('Graphics card: %s, %s' % (what[0], c.size_text(what[2])))
    if c.free_space(game) < 3e9:
        raise c.UserError('Only %s are free on the drive of the game. The work needs at least 3 GB, and the pictures come on top.' % c.size_text(c.free_space(game)))
    os.makedirs(m.at, exist_ok=True)
    m.parts()
    old = m.count()
    if not old or (m.empires and old.get('empires') is None):
        at = {'listing': (2, 25), 'labels': (25, 40), 'small portraits': (40, 42), 'destiny': (42, 52), 'pictures': (52, 72), 'empires': (72, 90)}
        now = ['listing']

        def on(e):
            if not e:
                return
            if 'count' in e:
                now[0] = e['count']
            a, b = at[now[0]]
            part = e.get('listing', e.get('counting', 0)) / max(1, e.get('of', 1))
            if 'counting' in e and now[0] == 'destiny':
                now[0], (a, b) = 'pictures', at['pictures']
            c.progress(round(a + (b - a) * part), 100, 'Counting the pictures of Empires' if now[0] == 'empires' else 'Counting the pictures of the game')
        code, last = m.call('hd_count.py', [os.path.join(c.data(game), 'linkdata')] + ([m.empires] if m.empires else []), on)
        if code:
            raise c.UserError('The pictures of the game could not be counted: %s' % last[:300])
        clear_old(m)
    c.progress(90, 100, 'Measuring the graphics card: %s' % what[0])
    measure(m.at, tool, what)
    m.save(counted=True)
    c.progress(100, 100, 'Ready')
    return {'status': status(game, port)}


def clear_old(m):
    """Pictures of an earlier build of the game, whose names nothing asks for any more."""
    pictures = c.read_json(os.path.join(m.at, 'count.json'), {})['pictures']
    redrawn = {n for n, w in pictures.items() if w[0] in ('labels', 'small portraits', 'destiny')}
    empires = {n for n, w in pictures.items() if w[0].startswith('empires ')}
    keep = {'hd': redrawn, 'hd_pack': set(pictures) - redrawn - empires, 'hd_empires': empires}
    n = 0
    for k, names in m.made().items():
        if k == 'hd_empires' and not empires:
            continue
        for f in names - keep[k]:
            os.remove(os.path.join(m.at, k, f + '.dds'))
            n += 1
    if n:
        c.log('%d pictures of an earlier version of the game were taken away.' % n)


class Course:
    """One bar over all of it. At first with the measured pace, then more and more with the real one."""

    def __init__(self, jobs, at):
        self.jobs, self.at, self.now, self.level = jobs, at, None, level_of(at)
        self.card, self.cpu = {}, [0, 0]                                # model: [megapixels, seconds]; [planned, real] seconds
        self.base, self.top, self.helping = {}, 0, 0
        self.pictures = sum(j.count - j.left for j in jobs)
        self.all = sum(j.count for j in jobs)
        self.inside, self.up, self.state, self.tile, self.since = 0, 0, 'working', 0, time.monotonic()
        self.told = 0

    def rate(self, model):
        planned = self.now.rates.get(model) or .1
        mp, s = self.card.get(model, (0, 0))
        w = min(1, s / 60)                                              # after a minute only what was seen counts
        return planned if s <= 0 or mp <= 0 else 1 / ((1 - w) / planned + w * s / mp)

    def left(self):
        rates = {m: self.rate(m) for m in (GOOD, SOFT)}
        planned, real = self.cpu
        w = min(1, real / 60)
        k = (1 - w) + w * real / planned if planned > 0 else 1
        t = sum(j.seconds(rates, k / parallel(self.level, j.maker in WORK)) for j in self.jobs if j.left)
        return t * (1.25 if self.level == 'low' else 1)

    def begin(self, job):
        self.now, self.helping, self.inside, self.up = job, 0, 0, 0
        self.base = dict(job.done)

    def on(self, e):
        j = self.now
        if e is None:
            if time.monotonic() - self.told > .9:
                self.show()
            return
        if 'state' in e and e['state'] in ('paused', 'working'):
            self.state = e['state']
        if 'group' in e and 'pictures' in e:
            found = next((x for x in self.jobs if x.group == e['group'] and x.maker == j.maker), None)
            if found and found is not j:
                self.end(j)                                             # the maker went on to its next group
                self.begin(found)
                j = found
        if e.get('card') == 'start':
            self.level, self.tile = e.get('level') or self.level, e['tile']
            self.base = dict(j.done)
            self.of, self.before = e['of'], e['of'] - e['mp']       # before: of this helping, done before a pause
        elif 'up' in e and e.get('model') in j.done:
            j.done[e['model']] = min(j.mp[e['model']], self.base[e['model']] + e['up'])
            if j.maker in ('world', 'empires'):
                self.up = (self.before + e['up']) / max(1e-9, self.of)
        elif e.get('card') == 'end' and e.get('model') in j.done:
            m = e['model']
            j.done[m] = min(j.mp[m], self.base[m] + e['mp'])
            old = self.card.get(m, (0, 0))
            fade = .5 if old[1] > 600 else 1                            # the pace of long ago says less
            self.card[m] = (old[0] * fade + e['mp'], old[1] * fade + e['seconds'])
        elif 'work' in e:
            before = j.part
            if j.maker in SHARES:
                parts, got = SHARES[j.maker], 0
                for name, share in parts.items():
                    if name == e['work']:
                        got += share * e['part']
                        break
                    got += share
                j.part = max(j.part, min(1, got))
                if e['work'] == 'outline':                              # hd_outline.py, the last step of the labels: the card has done its part
                    j.done = dict(j.mp)
                if e['work'] in ('lay', 'outline'):                     # inside: how many are finished, when more is done to some of them later
                    self.inside = max(self.inside, int(j.left * e.get('inside', e['part'])))
                self.clock(j, before)
            elif e['work'] == 'finish':
                self.inside += e['made']
                self.up = 0
                j.part = min(1, self.inside / max(1, j.left))
                self.cpu = [self.cpu[0] + j.cpu * (j.part - before) / parallel(self.level), self.cpu[1] + e['seconds'] + self.writing]
            elif e['work'] == 'write':
                self.writing = e['seconds']
        self.show()

    writing = 0
    clocked = 0

    def clock(self, j, before):
        """Work of the processor whose time nobody told: from one message to the next, without what the card took."""
        now = time.monotonic()
        if before and j.part > before and now - self.clocked < 120:
            self.cpu = [self.cpu[0] + j.cpu * (j.part - before) / parallel(self.level, True), self.cpu[1] + now - self.clocked]
        self.clocked = now

    def end(self, job):
        """What a job had is done, whatever it said."""
        job.done, job.part = dict(job.mp), 1
        self.pictures += job.left
        job.left, self.inside, self.up = 0, 0, 0

    def show(self):
        self.told = time.monotonic()
        j, left, spent = self.now, self.left(), 0
        whole = sum(sum(x.mp[m] / self.rate(m) for m in x.mp) + x.cpu / parallel(self.level, x.maker in WORK) for x in self.jobs)
        self.top = max(self.top, min(.999, 1 - left / max(left, whole, 1e-9)))
        # inside a helping: as far as the card is with it
        helping = min(j.left - self.inside, 400) if j.maker in ('world', 'empires') else 0
        mp = self.up * getattr(self, 'of', 0)
        seen = self.inside + min(helping, int(j.left * mp / max(1e-9, sum(j.mp.values())))) if j.maker in ('world', 'empires') else self.inside
        seen = min(seen, j.left)
        what = {'labels': 'Words drawn anew', 'small portraits': 'Small portraits drawn anew', 'destiny': 'Destiny and Edit Mode drawn anew'}.get(j.maker, NAMES[j.cat])
        c.say('progress', done=round(self.top * 1e5), total=100000, text=what, left=round(left), pictures=self.pictures + seen, of=self.all, inside=j.count - j.left + seen,
              inside_of=j.count, category=j.cat, state='paused' if c.read_json(os.path.join(self.at, 'control.json'), {}).get('pause') else self.state, level=self.level, tile=self.tile)


def awake(on):
    """Keeps Windows from going to sleep by itself; the screen may."""
    ctypes.windll.kernel32.SetThreadExecutionState(ctypes.c_uint32(0x80000001 if on else 0x80000000))


def into_game(m, quiet=False):
    """Second names of what is finished. False while the game runs: later then."""
    if hdlayers.hidden(m.game):
        m.save(waiting=False)
        return True
    if c.in_use(m.game):
        m.save(waiting=True)
        c.log('The game is running: the new pictures come into it when it is closed.')
        return False
    for k in hdlayers.KINDS:
        hdlayers.reconcile(m.game, k, quiet)
    m.save(waiting=False)
    return True


def run(game, port, chosen):
    tool, m = upscaler(), Maker(game, port)
    m.check_paths()
    card()
    if not m.count():
        raise c.UserError('The pictures have to be counted first.')
    if not c.read_json(os.path.join(m.at, 'card.json'), {}).get('rates'):
        raise c.UserError('The graphics card has to be measured first.')
    chosen = [i for i, _ in CATEGORIES if i in chosen]
    if not chosen:
        raise c.UserError('Choose at least one category.')
    m.parts()
    try:                                # what failed gets another chance with every start
        os.remove(os.path.join(m.at, 'failed.txt'))
    except FileNotFoundError:
        pass
    jobs = [j for j in m.jobs() if j.cat in chosen]
    need = sum(j.bytes_left for j in jobs) * (1 if c.can_link(os.path.join(game, c.EXE), game) else 2) + work_space(jobs)
    if any(j.left for j in jobs) and c.free_space(game) < need:
        raise c.UserError('There is not enough space on the drive of the game: %s are needed for this choice, with the work, and %s are free. Choose fewer categories.' % (
            c.size_text(need), c.size_text(c.free_space(game))))
    m.save(chosen=chosen, active=True, waiting=True)     # stays so when it is stopped or crashes: then the launcher puts in what is there
    course = Course(jobs, m.at)
    awake(True)
    try:
        for cat, makers in CATEGORIES:
            for maker, groups in makers:
                mine = [j for j in jobs if j.cat == cat and j.maker == maker and j.left]
                if not mine:
                    continue
                course.begin(mine[0])
                course.show()
                args = [tool]
                if maker == 'world':
                    args += [os.path.join(c.data(game), 'linkdata')] + [j.group for j in mine]
                elif maker == 'empires':
                    args += [m.empires] + [j.group for j in mine]
                code, last = m.call(SCRIPTS[maker], args, course.on)
                if code and maker != 'labels':          # that one also says so when single words did not come out right
                    raise c.UserError('%s: %s' % (NAMES[cat], last[:300]))
                for j in mine:
                    course.end(j)
                if maker in WORK:                       # what it kept for going on is not needed any more
                    there, wanted = m.made()['hd'], {n for n, w in m.count()['pictures'].items() if w[0] == maker}
                    if wanted <= there:
                        shutil.rmtree(os.path.join(m.at, 'hd_cache'), ignore_errors=True)
                    elif not wanted & there or code not in (0, 1):
                        raise c.UserError('%s: %s' % (NAMES[cat], last[:300]))
                    else:
                        with open(os.path.join(m.at, 'failed.txt'), 'a') as h:
                            h.write(''.join(n + '\n' for n in sorted(wanted - there)))
            if any(j.cat == cat for j in jobs):
                into_game(m, True)
                m.save(waiting=True)
    finally:
        awake(False)
    m.save(active=False)
    into_game(m, True)
    s = status(game, port)
    return {'status': s, 'made': sum(j.count for j in jobs), 'failed': len(m.names('failed.txt')), 'waiting': s['waiting']}


def show(game, on):
    c.need_closed(game)
    hdlayers.hide(game, not on)
    m = Maker(game)
    for k in hdlayers.KINDS:
        hdlayers.reconcile(game, k)
    m.save(waiting=False)
    return {}


def delete(game):
    """Everything that was made and counted. What else is in the game stays."""
    c.need_closed(game)
    at = home(game)
    if os.path.isdir(at):
        for k in hdlayers.KINDS:            # what others put into hd meanwhile is kept first
            hdlayers.reconcile(game, k)
        hdlayers.hide(game, True)
        for k in hdlayers.KINDS:
            hdlayers.reconcile(game, k)
        shutil.rmtree(at)
    return {}


def main(argv):
    p = argparse.ArgumentParser()
    p.add_argument('what', choices=['status', 'prepare', 'run', 'show', 'hide', 'delete'])
    p.add_argument('--game', required=True)
    p.add_argument('--port', default='')
    p.add_argument('--choose', default='')
    a = p.parse_args(argv)
    game = c.game_folder(a.game)
    return {'status': lambda: status(game, a.port), 'prepare': lambda: prepare(game, a.port), 'run': lambda: run(game, a.port, a.choose.split(',')),
            'show': lambda: show(game, True), 'hide': lambda: show(game, False), 'delete': lambda: delete(game)}[a.what]()


if __name__ == '__main__':
    c.run_tool(main)
