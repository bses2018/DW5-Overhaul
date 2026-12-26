r"""Runs the built Empires on a desktop of its own that nobody sees, without sound, and plays controller buttons.
hidden_run.py <DW5E-Recomp folder> <folder for what it writes> [step ...]
Steps: a number waits so many seconds; pic:NAME takes a picture (NAME.png); a button or several joined by "+" is pressed, "x5" after it five times
(up down left right start back l1 r1 l3 r3 cross circle square triangle); hold:BUTTONS:MS; key:N, a Windows key number the port knows (121 F10, 120 F9: a picture of its memory in cache\snapshots); stick:X:Y:MS with -100 to 100, rstick the right one; end: the program has to end.
Without steps: our menu is opened with L3+R3 and "Return to Dynasty Warriors 5" chosen.
Everything the program writes goes to that folder: no saves or settings of the player are touched."""
import ctypes as C, ctypes.wintypes as W, os, struct, sys, time, zlib
u, k, g = C.WinDLL('user32', use_last_error=True), C.WinDLL('kernel32', use_last_error=True), C.WinDLL('gdi32')
port, out = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
steps = sys.argv[3:] or '10 pic:game l3+r3 pic:menu down down down down cross pic:ask down cross end'.split()
u.SetProcessDpiAwarenessContext(C.c_void_p(-4))
data = os.path.join(port, 'dw5e-data')
os.makedirs(out, exist_ok=True)


class SI(C.Structure):
    _fields_ = [('cb', W.DWORD), ('r', W.LPWSTR), ('desktop', W.LPWSTR), ('title', W.LPWSTR)] + [(n, W.DWORD) for n in 'x y w h cx cy fill flags'.split()] + \
               [('show', W.WORD), ('r2', W.WORD), ('r3', C.c_void_p), ('i', W.HANDLE), ('o', W.HANDLE), ('e', W.HANDLE)]


class PI(C.Structure):
    _fields_ = [('p', W.HANDLE), ('t', W.HANDLE), ('pid', W.DWORD), ('tid', W.DWORD)]


for f in (u.CreateDesktopW, k.CreateJobObjectW, u.GetWindowDC, g.CreateCompatibleDC, g.CreateCompatibleBitmap):
    f.restype = C.c_void_p
name = 'dw5empires_test'
desk = u.CreateDesktopW(name, None, None, 0, 0x10000000, None)   # GENERIC_ALL
assert desk, C.get_last_error()
assert u.SetThreadDesktop(C.c_void_p(desk)), C.get_last_error()
job = k.CreateJobObjectW(None, None)
limit = (C.c_ubyte * 144)()
C.cast(C.byref(limit, 16), C.POINTER(W.DWORD))[0] = 0x2000        # ends with this script
assert k.SetInformationJobObject(C.c_void_p(job), 9, limit, 144), C.get_last_error()
args = dict(game_data_root=data + r'\game\files', user_data_root=out + r'\user-data', config_root=out, log_file=out + r'\runtime.log',
            cache_root=out + r'\cache', gpu_plugin='xenos', fullscreen='false', window_width=1280, window_height=720, audio_mute='true')
args.update(a.split('=', 1) for a in os.environ.get('DW5_RUN_ARGS', '').split())   # as "fullscreen=true monitor=1"
if 'window_width' in os.environ.get('DW5_RUN_ARGS', ''):   # the port takes a window size for that of the console's display: that one stays 16:9 (1280 x 720 would count as not set)
    args.setdefault('video_mode_width', 1281), args.setdefault('video_mode_height', 721)
command = '"%s"' % (data + r'\build\dw5e.exe') + ''.join(' "--%s=%s"' % a for a in args.items())
os.environ['DW5_RETURN_TO'] = str(os.getpid())
pads = os.environ['DW5_TEST_INPUT'] = os.path.join(out, 'pad.txt')
si, pi = SI(), PI()
si.cb, si.desktop = C.sizeof(SI), 'WinSta0\\' + name
assert k.CreateProcessW(None, C.create_unicode_buffer(command), None, None, False, 0x4 | 0x4000, None, data + r'\build', C.byref(si), C.byref(pi)), C.get_last_error()
k.AssignProcessToJobObject(C.c_void_p(job), C.c_void_p(pi.p))
k.ResumeThread(C.c_void_p(pi.t))
began = time.time()


def say(*a):
    print('%5.1f s' % (time.time() - began), *a, flush=True)


def alive():
    return k.WaitForSingleObject(C.c_void_p(pi.p), 0) == 258


def window():
    found = []

    @C.WINFUNCTYPE(W.BOOL, C.c_void_p, C.c_void_p)
    def each(h, _):
        pid = W.DWORD()
        u.GetWindowThreadProcessId(C.c_void_p(h), C.byref(pid))
        if pid.value == pi.pid and u.IsWindowVisible(C.c_void_p(h)):
            t = C.create_unicode_buffer(200)
            u.GetWindowTextW(C.c_void_p(h), t, 200)
            found.append((h, t.value))
        return True
    u.EnumDesktopWindows(C.c_void_p(desk), each, None)
    return found


PAD = {'up': 1, 'down': 2, 'left': 4, 'right': 8, 'start': 0x10, 'back': 0x20, 'l3': 0x40, 'r3': 0x80, 'l1': 0x100, 'r1': 0x200,
       'cross': 0x1000, 'circle': 0x2000, 'square': 0x4000, 'triangle': 0x8000}


def play(lines):
    """Lines of (buttons, x, y, ms) are given to the program, which plays them."""
    with open(pads + '.tmp', 'w') as f:
        f.write('\n'.join('%x %d %d %d %d %d' % (n[0], n[1], n[2], n[5] if len(n) > 5 else 0, n[3], n[4] if len(n) > 4 else 0) for n in lines))
    os.replace(pads + '.tmp', pads)
    time.sleep(sum(n[3] for n in lines) / 1000 + .15)


def bits(names):
    return sum(PAD[n] for n in names.split('+'))


def picture(h, to):
    r = W.RECT()
    u.GetClientRect(C.c_void_p(h), C.byref(r))
    w, t = r.right, r.bottom
    dc = u.GetWindowDC(C.c_void_p(h))
    mem = g.CreateCompatibleDC(C.c_void_p(dc))
    bmp = g.CreateCompatibleBitmap(C.c_void_p(dc), w, t)
    g.SelectObject(C.c_void_p(mem), C.c_void_p(bmp))
    ok = u.PrintWindow(C.c_void_p(h), C.c_void_p(mem), 3)
    head = C.create_string_buffer(struct.pack('<IiiHHIIiiII', 40, w, -t, 1, 32, 0, 0, 0, 0, 0, 0), 40)
    px = (C.c_ubyte * (w * t * 4))()
    g.GetDIBits(C.c_void_p(mem), C.c_void_p(bmp), 0, t, px, head, 0)
    b = bytes(px)
    raw = b''.join(b'\0' + bytes(v for i in range(y * w * 4, (y + 1) * w * 4, 4) for v in (b[i + 2], b[i + 1], b[i])) for y in range(t))
    part = lambda n, d: struct.pack('>I', len(d)) + n + d + struct.pack('>I', zlib.crc32(n + d))
    with open(os.path.join(out, to + '.png'), 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + part(b'IHDR', struct.pack('>IIBBBBB', w, t, 8, 2, 0, 0, 0)) + part(b'IDAT', zlib.compress(raw, 1)) + part(b'IEND', b''))
    say('picture', to, w, t, 'ok' if ok else 'failed', 'black' if not any(b[::97]) else '')


def code():
    c = W.DWORD()
    k.GetExitCodeProcess(C.c_void_p(pi.p), C.byref(c))
    return c.value


def fail(why):
    say('FAILED:', why)
    sys.exit(1)


h = None
while alive() and not h and time.time() - began < 15:
    h = next((w for w, title in window() if title), None)
    time.sleep(.1)
if not h:
    fail('no window' if alive() else 'ended by itself, code %08X' % code())
say('on the screen')
for step in steps:
    if step == 'end':
        k.WaitForSingleObject(C.c_void_p(pi.p), 10000)
        if alive():
            fail('still running; it is ended now')
        say('ended, code %d' % code())
        sys.exit(code() != 0)
    if not alive():
        fail('ended before "%s", code %08X' % (step, code()))
    kind, *rest = step.split(':')
    if kind == 'pic':
        picture(h, rest[0])
    elif kind == 'hold':
        play([(bits(rest[0]), 0, 0, int(rest[1])), (0, 0, 0, 200)])
    elif kind == 'key':
        play([(0, 0, 0, 300, int(rest[0]))])
    elif kind == 'stick':
        play([(0, int(rest[0]) * 327, int(rest[1]) * 327, int(rest[2])), (0, 0, 0, 200)])
    elif kind == 'rstick':
        x, y = (int(v) * 31 // 100 & 63 for v in rest[:2])
        play([(0, 0, 0, int(rest[2]), 0, x << 2 | y << 8), (0, 0, 0, 200)])
    elif kind.replace('.', '').isdigit():
        time.sleep(float(kind))
    else:
        name, _, times = kind.partition('x') if kind[-1].isdigit() and 'x' in kind else (kind, '', '')
        play([(bits(name), 0, 0, 100), (0, 0, 0, 300)] * int(times or 1))
say('done, %s' % ('running; it is ended now' if alive() else 'ended by itself, code %08X' % code()))
