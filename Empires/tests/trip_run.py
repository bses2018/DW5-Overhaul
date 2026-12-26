r"""Runs Dynasty Warriors 5 itself on a desktop of its own that nobody sees: to the row EMPIRES, into Empires, back, as often as told.
trip_run.py <game folder, a test copy> <folder for pictures> <DW5E-Recomp folder or a stand-in> [times] ["script lines;..." to run at the end]
A stand-in is a folder with dw5e-data\build\dw5e.exe (any program with a window that ends by itself) and dw5e-data\game\files.
The game folder has to be a copy made for tests: its dw5overhaul.ini and dw5empires.ini are written here."""
import shutil, ctypes as C, ctypes.wintypes as W, os, subprocess, sys, time
u, k = C.WinDLL('user32', use_last_error=True), C.WinDLL('kernel32', use_last_error=True)
game, out, port = map(os.path.abspath, sys.argv[1:4])
times = int(sys.argv[4]) if len(sys.argv) > 4 else 2
last = sys.argv[5].split(';') if len(sys.argv) > 5 else []
exe = 'Shin Sangokumusou 4 Special.exe'
assert os.path.basename(game).startswith('test_') and os.path.basename(game) != 'test_english', 'only a test copy'
running = subprocess.run(['tasklist'], capture_output=True, text=True, errors='replace').stdout.lower()
assert 'shin sangoku' not in running and ('dw5e.exe' not in running or os.environ.get('DW5_TRIP_BESIDE')), 'a game is running'
os.makedirs(out, exist_ok=True)
os.makedirs(game + r'\shots', exist_ok=True)
home = game + r'\dw5ude' if os.path.exists(game + r'\dw5ude\dw5english.dat') else game     # where the DLL reads its files
with open(home + r'\dw5overhaul.ini', 'w') as f:
    f.write('[window]\npause_in_background=0\n[text]\nenglish=1\n[Display]\nresolution=1280x720\nborderless=1\n[Textures]\nhd_labels=1\n[Diagnostics]\nfault_log=1\n[HDR]\nenabled=1\n' if not os.environ.get('DW5_TRIP_INI') else open(os.environ['DW5_TRIP_INI']).read())
with open(home + r'\dw5empires.ini', 'w', encoding='utf-16') as f:
    f.write('[empires]\nfolder=%s\nexe=dw5e-data\\build\\dw5e.exe\nversion=test\nstatus=ready\n' % port)
log = home + r'\dw5overhaul.log'
if os.path.exists(log):
    os.remove(log)                          # an old one would be taken for this run's
u.CreateDesktopW.restype = k.CreateJobObjectW.restype = C.c_void_p
desk = u.CreateDesktopW('dw5trip_test', None, None, 0, 0x10000000, None)
assert desk, C.get_last_error()


class SI(C.Structure):
    _fields_ = [('cb', W.DWORD), ('r', W.LPWSTR), ('desktop', W.LPWSTR), ('title', W.LPWSTR)] + [(n, W.DWORD) for n in 'x y w h cx cy fill flags'.split()] + \
               [('show', W.WORD), ('r2', W.WORD), ('r3', C.c_void_p), ('i', W.HANDLE), ('o', W.HANDLE), ('e', W.HANDLE)]


class PI(C.Structure):
    _fields_ = [('p', W.HANDLE), ('t', W.HANDLE), ('pid', W.DWORD), ('tid', W.DWORD)]


# The game uses the real save folder. Held open like this it can be read by the game but not written to, whatever a script presses.
folder = C.create_unicode_buffer(260)
C.windll.shell32.SHGetFolderPathW(None, 5, None, 0, folder)
k.CreateFileW.restype, k.CreateFileW.argtypes = C.c_void_p, [W.LPCWSTR, W.DWORD, W.DWORD, C.c_void_p, W.DWORD, W.DWORD, C.c_void_p]
held = []
for d, _, files in os.walk(folder.value + r'\KOEI\Shin Sangokumusou 4 Special\Savedata'):
    for n in files:
        h = k.CreateFileW(os.path.join(d, n), 0x80000000, 1, None, 3, 0, None)
        assert h not in (None, C.c_void_p(-1).value), 'cannot protect the save ' + n
        held.append(h)
job = k.CreateJobObjectW(None, None)
limit = (C.c_ubyte * 144)()
C.cast(C.byref(limit, 16), C.POINTER(W.DWORD))[0] = 0x2000        # all of it ends with this script
assert k.SetInformationJobObject(C.c_void_p(job), 9, limit, 144), C.get_last_error()
os.environ['__COMPAT_LAYER'] = 'RedirectDrvMgt RunAsInvoker'
os.environ['REX_AUDIO_MUTE'] = 'true'            # the real Empires, if it is that
pads = os.environ['DW5_TEST_INPUT'] = os.path.join(os.path.abspath(out), 'pad.txt')
LEAVE = [0xC0, 0, 0x2, 0, 0x2, 0, 0x2, 0, 0x2, 0, 0x1000, 0, 0x2, 0, 0x1000, 0]   # L3+R3, down four times, cross, down, cross: Return to Dynasty Warriors 5
AGAIN = [0xC0, 0, 0x2, 0, 0x1000, 0, 0x1, 0, 0x1000, 0, 0x2, 0, 0x1000, 0]   # down, cross: Settings; up: the last row, cross, down, cross: Restart Empires
si, pi = SI(), PI()
si.cb = C.sizeof(SI)
si.desktop = 'WinSta0\\dw5trip_test'          # always hidden: never on the user's desktop
began, start = time.time(), time.strftime('%H:%M:%S')
assert k.CreateProcessW(None, C.create_unicode_buffer('"%s\\%s"' % (game, exe)), None, None, False, 4, None, game, C.byref(si), C.byref(pi)), C.get_last_error()
k.AssignProcessToJobObject(C.c_void_p(job), C.c_void_p(pi.p))
k.ResumeThread(C.c_void_p(pi.t))


def say(*a):
    print('%5.1f s' % (time.time() - began), *a, flush=True)


def text():
    try:
        return open(log, encoding='utf-8', errors='replace').read()
    except OSError:
        return ''


def alive():
    t = subprocess.run(['tasklist', '/fo', 'csv', '/nh'], capture_output=True, text=True, errors='replace').stdout
    return [l.split('","')[1] for l in t.splitlines() if l.lower().startswith('"shin sangoku')]


def started():
    code = W.DWORD()
    assert k.GetExitCodeProcess(C.c_void_p(pi.p), C.byref(code)), C.get_last_error()
    return code.value


def until(what, seconds, count=1):
    end = time.time() + seconds
    while time.time() < end:
        t = text()
        if t.count(what) >= count:
            return True
        if ' fault: C' in t:
            say('FAILED: the game crashed'), print('\n'.join(l for l in t.splitlines() if 'fault:' in l or 'empires:' in l)), sys.exit(1)
        time.sleep(.1)
    return False


def play(lines, wait):
    with open(game + r'\dw5_input.tmp', 'w') as f:
        f.write('\n'.join(lines) + '\n')
    os.replace(game + r'\dw5_input.tmp', game + r'\dw5_input.txt')
    until('no such line', wait)


def shot(name):
    p = game + r'\shots\%s.bmp' % name
    if os.path.exists(p):
        os.remove(p)
    play(['SHOT ' + name], 1)
    if os.path.exists(p):
        shutil.move(p, os.path.join(out, name + '.bmp'))
        say('picture', name)
    else:
        say('no picture', name)


if not until('window: set up', 20):
    say('FAILED: no window'), print(text()[-1500:]), sys.exit(1)
say('on the hidden desktop; running:', alive(), '| process started by this script: %d, code %08X' % (pi.pid, started()))
if os.path.exists(game + r'\shots\end.bmp'):
    os.remove(game + r'\shots\end.bmp')
def close():                                    # the step CLOSE: the window's own close button, and Yes to its question
    u.SetThreadDesktop.argtypes, u.PostMessageW.argtypes = [C.c_void_p], [W.HWND, W.UINT, C.c_void_p, C.c_void_p]
    assert u.SetThreadDesktop(desk), C.get_last_error()
    found = []

    @C.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def each(w, _):
        pid = W.DWORD()
        u.GetWindowThreadProcessId(w, C.byref(pid))
        if u.IsWindowVisible(w):
            name = C.create_unicode_buffer(99)
            u.GetClassNameW(w, name, 99)
            found.append((w, pid.value, name.value))
        return True
    u.EnumDesktopWindows(C.c_void_p(desk), each, 0)
    mine = alive()
    ours = [(w, name) for w, pid, name in found if str(pid) in mine]
    say('closing', ours)
    for w, name in ours:
        if name == 'SM4PC':
            say('posted:', bool(u.PostMessageW(w, 0x10, None, None)))
    for _ in range(20):
        found.clear()
        u.EnumDesktopWindows(C.c_void_p(desk), each, 0)
        for w, _, name in found:
            if name == '#32770':
                u.PostMessageW(w, 0x111, 6, None)
        if not alive():
            break
        time.sleep(.3)
    say('left running:', alive()), print('\n'.join(l for l in text().splitlines() if 'fault:' in l and 'logger' not in l) or 'no fault')


for step in (last if times == 0 else []):
    if step == 'CLOSE':
        close()
        continue
    shot(step.split()[1]) if step.startswith('SHOT') else play([step], float(step.split()[-1]) / 1000 + .3)
if times == 0:
    sys.exit()

def press(key, wait):
    play([key + ' 80'], .4)
    until('no such line', wait)


play(['WAIT 3000'], 3.3)
for i in range(6 if times < 9 else 0):                              # logos, opening, prologue: skipped; one press too many opens the first mode, so look first
    if 'mainmenu' in os.environ.get('DW5_TRIP_AT', '') and i == int(os.environ['DW5_TRIP_AT'].split(':')[1]):
        break
    press('START', 2.6)
press('A', 5)
shot('menu')


def title():                                    # the red letters of the title: the menu needs one more press
    from PIL import Image
    p = os.path.join(out, 'menu.bmp')
    if not os.path.exists(p):
        return False
    im = Image.open(p).convert('RGB').resize((640, 360)).crop((110, 60, 360, 190))
    return sum(r > 150 and g < 60 and b < 60 for r, g, b in im.getdata()) > 1500


for i in range(3):
    if not title():
        break
    say('still at the title')
    press('A', 5)
    shot('menu')
for i in range(int(os.environ.get('DW5_TRIP_UP', 4))):
    press('UP', .9)
shot('row')
again = int(os.environ.get('DW5_TRIP_AGAIN', 0))        # so often "Restart Empires now" in the first trip, with the real Empires
runs = 0
for n in range(1, times + 1):
    press('A', .1)
    for buttons in ([AGAIN] * again if n == 1 else []) + [LEAVE]:
        runs += 1
        if os.path.exists(os.path.join(port, 'dw5e-data', 'tools')) and until('empires: on the screen', 20, runs):   # the real one
            time.sleep(7)
            with open(pads + '.tmp', 'w') as f:
                f.write(''.join('%x 0 0 0 %d 0\n' % (b, 100 if b else 350) for b in buttons))
            os.replace(pads + '.tmp', pads)
        if buttons is AGAIN:
            say('started again' if until('to be started again', 40, runs) else 'FAILED: not started again')
    if not until('empires: ended', 40, runs):
        shot('lost'), say('FAILED: trip', n, 'did not happen'), print('\n'.join(text().splitlines()[-12:])), sys.exit(1)
    say('trip', n, 'ended')
    until('no such line', 6)                    # the menu loads and fades in; a crash ends the script inside until
    shot('back%d' % n)
until('no such line', 3)
game_runs = alive()
say('running at the end:', game_runs, '| process started by this script: code %08X' % started())
play(['SHOT end'], 1.5)                         # a game that hangs would not take this
answers = os.path.exists(game + r'\shots\end.bmp')
print('PASSED' if game_runs and answers else 'FAILED: running %s, answers %s' % (game_runs, answers))
