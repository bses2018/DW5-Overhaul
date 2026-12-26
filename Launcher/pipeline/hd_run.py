"""What the makers of large pictures (hd_world, hd_empires, hd_labels, hd_portraits, modes/hd_modes) share: where they work, how hard, the
run of the upscaler with what can go wrong in it, and how far they are.

From the command line nothing of this has to be known. The launcher sets, in the environment:
  DW5_HD          folder for hd, hd_pack, hd_empires and their work (else build)
  DW5_HD_CONTROL  a JSON file, read again before every helping and while the upscaler works: {"level": "low|normal|high", "pause": false}
  DW5_HD_JSON     1: what is reached also as lines "@{...}" on the standard output
  DW5_HD_INDEX    folder with the index files of the archives, when they are not beside them (a game with mods)
Older ones stay: DW5_HD_AT_ONCE, DW5_HD_TILE, DW5_HD_WORKERS, and an empty file "pause" in the work folder."""
import collections, ctypes, json, os, subprocess, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.environ['DW5_HD']
SMALLEST = 32
ROOM = 2 << 30                      # so much stays free on the drive
LEVELS = {                          # pictures the upscaler loads, enlarges and saves at once; processor priority; share of rest; megapixels a helping
    'low': dict(jobs='1:1:1', flags=0x40, rest=.25, helping=10),
    'normal': dict(jobs='2:1:2', flags=0x4000, rest=0, helping=20),
    'high': dict(jobs='4:%d:6', flags=0x20, rest=0, helping=40)}


def tell(**kw):
    if os.environ.get('DW5_HD_JSON'):
        print('@' + json.dumps(kw), flush=True)


def control():
    try:
        with open(os.environ['DW5_HD_CONTROL'], encoding='utf-8') as t:
            c = json.load(t)
        return {'level': c.get('level') if c.get('level') in LEVELS else 'normal', 'pause': bool(c.get('pause'))}
    except (KeyError, OSError, ValueError, AttributeError):     # not there, or being written just now
        return {'level': 'normal' if os.environ.get('DW5_HD_CONTROL') else None, 'pause': False}


def paused(*folders):
    return control()['pause'] or any(os.path.exists(os.path.join(f, 'pause')) for f in folders)


def wait(*folders):
    """While somebody wants the graphics card for something else."""
    if paused(*folders):
        tell(state='paused')
        while paused(*folders):
            time.sleep(1)
        tell(state='working')


def memory():
    """Free memory in bytes."""
    class Status(ctypes.Structure):
        _fields_ = [('size', ctypes.c_ulong), ('load', ctypes.c_ulong)] + [(n, ctypes.c_ulonglong) for n in ('all', 'free', 'pages', 'free_pages', 'v', 'free_v', 'x')]
    s = Status(ctypes.sizeof(Status))
    ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(s))
    return s.free


def workers(usual):
    """How many processes: what the command line always had, or by the level. The largest pictures take more than a gigabyte each."""
    level = control()['level']
    if not level or os.environ.get('DW5_HD_WORKERS'):
        return int(os.environ.get('DW5_HD_WORKERS', usual))
    cores = os.cpu_count() or 4
    n = {'low': cores // 6, 'normal': cores // 3, 'high': cores * 3 // 4}[level]
    most = {'low': usual // 3, 'normal': max(usual // 2, min(usual, 3)), 'high': usual}[level]
    return max(1, min(n, most, int(memory() / 1.5e9)))


def quiet(*more):
    """For the start of each worker: its priority. more: another function to call."""
    level = control()['level']
    if level:
        ctypes.windll.kernel32.SetPriorityClass(ctypes.c_void_p(-1), LEVELS[level]['flags'])
    for f in more:
        f()


class Pool:
    """A ProcessPoolExecutor that follows the level: made anew when it asks for another number of processes."""

    def __init__(self, usual, *more):
        self.usual, self.more, self.now, self.ex = usual, more, None, None

    def map(self, *a, **kw):
        from concurrent.futures import ProcessPoolExecutor
        level = control()['level']
        if self.ex is None or self.now != level:
            self.close()
            self.now, self.ex = level, ProcessPoolExecutor(workers(self.usual), initializer=quiet, initargs=self.more)
        return self.ex.map(*a, **kw)

    def close(self):
        if self.ex:
            self.ex.shutdown()
        self.ex = None

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()


def helping():
    level = control()['level']
    return LEVELS[level]['helping'] if level else 40


def rest(seconds):
    """After a helping that took so long."""
    level = control()['level']
    if level and LEVELS[level]['rest']:
        time.sleep(min(20, seconds * LEVELS[level]['rest']))


def room(folder=None):
    import shutil
    free = shutil.disk_usage(folder or ROOT).free
    if free < ROOM:
        tell(state='full', free=free)
        raise SystemExit('The drive is nearly full: %.1f GB are free. Make room and go on.' % (free / 1e9))


def size_of(path):
    """(width, height) of a PNG that is whole, else None."""
    try:
        with open(path, 'rb') as t:
            head = t.read(24)
            t.seek(-8, 2)
            if head[:8] == b'\x89PNG\r\n\x1a\n' and t.read(4) == b'IEND':
                return int.from_bytes(head[16:20], 'big'), int.from_bytes(head[20:24], 'big')
    except OSError:
        pass


def settle(src, out):
    """Takes what is finished off the waiting list, and away what a stopped run left half written. Returns {name: megapixels} still waiting."""
    there, left = set(os.listdir(out)), {}
    for n in os.listdir(src):
        p, q = os.path.join(src, n), os.path.join(out, n)
        a = size_of(p)
        if n in there:
            b = size_of(q)
            if a and b == (a[0] * 4, a[1] * 4):
                os.remove(p)
                continue
            os.remove(q)
        left[n] = a[0] * a[1] / 1e6 if a else 0
    return left


def card():
    """What was learned about this card: the tile that worked."""
    if not os.environ.get('DW5_HD'):
        return {}
    try:
        return json.load(open(os.path.join(ROOT, 'card.json')))
    except (OSError, ValueError):
        return {}


def remember(**kw):
    if not os.environ.get('DW5_HD'):
        return
    d = {**card(), **kw}
    with open(os.path.join(ROOT, 'card.json.new'), 'w') as t:
        json.dump(d, t)
    os.replace(os.path.join(ROOT, 'card.json.new'), os.path.join(ROOT, 'card.json'))


def trouble(said):
    """The card could not do it (not: one file could not be read)."""
    return any('failed' in s and 'vk' in s for s in list(said))


def one_run(tool, src, out, model, jobs, tile, flags, folders, wanted):
    """The upscaler once. Returns (exit code or None when it was paused, its last words)."""
    said, total, seen, t0 = collections.deque(maxlen=40), sum(wanted.values()), 0, time.time()
    p = subprocess.Popen([tool, '-i', src, '-o', out, '-n', model, '-s', '4', '-j', jobs, '-t', str(tile)], stdin=subprocess.DEVNULL,
                         stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True, errors='replace', creationflags=flags | 0x08000000)

    def listen():
        for line in p.stderr:
            line = line.strip()
            if line and not line.endswith('%'):
                said.append(line)
    t = threading.Thread(target=listen, daemon=True)
    t.start()
    while True:
        try:
            p.wait(.4)
            break
        except subprocess.TimeoutExpired:
            pass
        done = [n for n in os.listdir(out) if n in wanted]
        if len(done) != seen:
            seen = len(done)
            tell(up=sum(wanted[n] for n in done), of=total, model=model, seconds=time.time() - t0)
        if paused(*folders):
            subprocess.run(['taskkill', '/F', '/T', '/PID', str(p.pid)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=0x08000000)
            p.wait()
            break
        # Out of memory it goes on and saves black pictures: no use in waiting for the end.
        if trouble(said):
            subprocess.run(['taskkill', '/F', '/T', '/PID', str(p.pid)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=0x08000000)
            p.wait()
            break
    t.join(5)
    p.stderr.close()
    bad = trouble(said)
    return None if not bad and paused(*folders) else 1 if bad else p.returncode, list(said)


def upscale(tool, src, out, model='realesrgan-x4plus', folders=(), usual=None):
    """Everything in src four times as large in out. What is finished leaves src. Smaller tiles when the card cannot do it, once more for
    what failed. Returns (names that are left, last words). usual: -j of the command line."""
    tile, tries, said = int(os.environ.get('DW5_HD_TILE') or card().get('tile', 0)), 0, []
    left = settle(src, out)
    total = sum(left.values())
    while left:
        wait(*folders)
        level = control()['level']
        how = LEVELS[level or 'high']
        at_once = 1 if tries else int(os.environ.get('DW5_HD_AT_ONCE') or card().get('at_once', 2))
        jobs = usual if usual and not level else how['jobs'] % at_once if '%' in how['jobs'] else how['jobs']
        before = set(os.listdir(out))
        tell(card='start', mp=sum(left.values()), of=total, model=model, tile=tile, level=level)
        t0 = time.time()
        try:
            code, said = one_run(tool, src, out, model, jobs, tile, how['flags'] if level else 0x4000, folders, left)
        except OSError as e:
            raise SystemExit('The upscaler could not be started: %s. Antivirus software may have stopped it.' % e)
        wrong = code == 1 and trouble(said)
        if wrong:                   # what it saved on the way may be black
            for n in set(os.listdir(out)) - before:
                os.remove(os.path.join(out, n))
        was, left = sum(left.values()), settle(src, out)
        tell(card='end', mp=was - sum(left.values()), seconds=time.time() - t0, model=model)
        if code is None:
            continue
        if left:
            tries += 1
            if wrong or code:
                # 0: it chooses by the memory, at most 200
                tile = 128 if tile == 0 or tile > 128 else max(SMALLEST, tile // 2)
                tell(card='smaller', tile=tile, text=' / '.join(said[-3:])[:300])
                print('the upscaler failed (%s): once more with tiles of %d' % (' / '.join(said[-3:])[:200], tile), flush=True)
            if tries > (4 if wrong or code else 1):
                break
        elif tries and not os.environ.get('DW5_HD_TILE') and tile:
            remember(tile=tile, at_once=1)
    return sorted(left), said


def note(file, names):
    """For the next start. Only with the launcher: from the command line everything is tried again, as ever."""
    if names and os.environ.get('DW5_HD'):
        with open(os.path.join(ROOT, file), 'a') as t:
            t.write(''.join(n + '\n' for n in names))


def left_out(*files):
    return set().union(*map(names_in, files)) if os.environ.get('DW5_HD') else set()


def names_in(file):
    try:
        return set(open(os.path.join(ROOT, file)).read().split())
    except OSError:
        return set()
