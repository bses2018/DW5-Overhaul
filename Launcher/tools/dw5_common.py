"""What the launcher's tools share: messages to the launcher, cancelling, and writing files so that nothing else changes with them.

Messages are JSON, one a line: {"type": "progress", "done", "total", "text"}, {"type": "log", "text"}, {"type": "result", ...} at the
end, or {"type": "error", "text"}. With --ipc a line "cancel" on the standard input, or its end, stops the tool at the next safe place."""
import ctypes
import json
import os
import shutil
import sys
import threading
import time

EXE = 'Shin Sangokumusou 4 Special.exe'
OWN = 'dw5ude'                      # our folder in the game folder
CHUNK = 1 << 22
_cancel = threading.Event()
_lock = threading.Lock()
_last = [0.0]


class UserError(Exception):
    """Something the player can act on; shown as it is."""


class Cancelled(Exception):
    pass


def say(type_, **kw):
    with _lock:
        sys.stdout.write(json.dumps(dict(type=type_, **kw), ensure_ascii=True) + '\n')
        sys.stdout.flush()


def log(text):
    say('log', text=text)


def progress(done, total, text):
    now = time.monotonic()
    if done >= total or now - _last[0] > 0.1:
        _last[0] = now
        say('progress', done=done, total=total, text=text)


def check_cancel():
    if _cancel.is_set():
        raise Cancelled()


def run_tool(main):
    """Runs main(args) and turns what goes wrong into one message. Exit code: 0 done, 1 error, 2 cancelled."""
    args = sys.argv[1:]
    if '--ipc' in args:
        args.remove('--ipc')

        def listen():
            # Never a read that waits: loading a library asks Windows about the standard input, and that question would stand in line
            # behind the read until the launcher closes the pipe (soundfile did: the check of the Install page never ended).
            import msvcrt
            pipe, n, text = ctypes.c_void_p(msvcrt.get_osfhandle(0)), ctypes.c_uint32(), b''
            while ctypes.windll.kernel32.PeekNamedPipe(pipe, None, 0, None, ctypes.byref(n), None):
                if n.value:
                    text += os.read(0, n.value)
                    if b'cancel' in text.split():
                        break
                time.sleep(0.1)
            _cancel.set()
        threading.Thread(target=listen, daemon=True).start()
    code = 0
    try:
        say('result', **(main(args) or {}))
    except Cancelled:
        say('error', text='Cancelled.', cancelled=True)
        code = 2
    except UserError as e:
        say('error', text=str(e))
        code = 1
    except PermissionError as e:
        say('error', text='Windows does not allow writing to %s. Close the game and other programs that use it, or choose another '
                          'folder.' % (e.filename2 or e.filename))
        code = 1
    except OSError as e:
        say('error', text='%s: %s' % (e.strerror or type(e).__name__, e.filename or '') if e.errno else str(e))
        code = 1
    except Exception as e:
        import traceback
        for line in traceback.format_exc().rstrip().splitlines():
            log(line)
        say('error', text='Unexpected fault: %s: %s' % (type(e).__name__, e))
        code = 1
    sys.stdout.flush()
    os._exit(code)      # the thread that waits for "cancel" may still hold the standard input


# --- files -----------------------------------------------------------------------------------------------------------------

def same_volume(a, b):
    return os.stat(a).st_dev == os.stat(b).st_dev


def existing_parent(path):
    path = os.path.abspath(path)
    while not os.path.isdir(path):
        up = os.path.dirname(path)
        if up == path:
            raise UserError('There is no such drive: ' + path)
        path = up
    return path


def free_space(path):
    return shutil.disk_usage(existing_parent(path)).free


def can_link(src, folder):
    """Whether src can have a second name in folder: the same volume, and one that knows hard links. Only asks, writes nothing."""
    folder = existing_parent(folder)
    if not same_volume(src, folder):
        return False
    k, root, flags = ctypes.windll.kernel32, ctypes.create_unicode_buffer(1024), ctypes.c_uint32()
    return bool(k.GetVolumePathNameW(folder, root, 1024) and k.GetVolumeInformationW(root, None, 0, None, None, ctypes.byref(flags), None, 0)
                and flags.value & 0x00400000)       # FILE_SUPPORTS_HARD_LINKS


def copy(src, dst, on_bytes=None):
    """A new file dst. Never into an existing one: that could be a second name of something else."""
    if os.path.lexists(dst):
        os.remove(dst)
    try:
        with open(src, 'rb') as a, open(dst, 'xb') as b:
            while True:
                check_cancel()
                d = a.read(CHUNK)
                if not d:
                    break
                b.write(d)
                if on_bytes:
                    on_bytes(len(d))
        shutil.copystat(src, dst)
    except BaseException:
        if os.path.exists(dst):
            os.remove(dst)
        raise


def place(src, dst, link=True, on_bytes=None):
    """dst becomes src: a second name for the same file, or a copy. The change happens at once. Returns whether it was linked."""
    if os.path.exists(dst) and os.path.samefile(src, dst):
        return True
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    tmp = dst + '.new'
    if os.path.lexists(tmp):
        os.remove(tmp)
    linked = False
    if link:
        try:
            os.link(src, tmp)
            linked = True
        except OSError:
            pass
    if not linked:
        copy(src, tmp, on_bytes)
    try:
        os.replace(tmp, dst)
    except BaseException:
        os.remove(tmp)
        raise
    return linked


def write_atomic(path, data):
    if isinstance(data, str):
        data = data.encode('utf-8')
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    tmp = path + '.new'
    if os.path.lexists(tmp):
        os.remove(tmp)
    with open(tmp, 'xb') as h:
        h.write(data)
        h.flush()
        os.fsync(h.fileno())
    os.replace(tmp, path)


def read_json(path, default=None):
    try:
        with open(path, encoding='utf-8-sig') as h:
            return json.load(h)
    except (OSError, ValueError):
        return default


def write_json(path, value):
    write_atomic(path, json.dumps(value, indent=1, ensure_ascii=False, sort_keys=True))


def size_text(n):
    return '%.1f TB' % (n / 1e12) if n >= 1e12 else '%.1f GB' % (n / 1e9) if n >= 1e9 else '%.0f MB' % (n / 1e6) if n >= 1e6 else '%d KB' % (n // 1000 + 1)


def in_use(folder):
    """Whether the game of this folder runs: Windows keeps the program file of a running game from being opened for writing.
    Opening it changes nothing."""
    path = os.path.join(folder, EXE)
    if not os.path.exists(path):
        return False
    k = ctypes.WinDLL('kernel32', use_last_error=True)
    k.CreateFileW.restype = ctypes.c_void_p
    k.CreateFileW.argtypes = [ctypes.c_wchar_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]
    h = k.CreateFileW(path, 0x40000000, 7, None, 3, 0, None)
    if h == ctypes.c_void_p(-1).value:
        return ctypes.get_last_error() == 32    # in use; anything else (read-only ...) says nothing about it
    k.CloseHandle(ctypes.c_void_p(h))
    return False


def need_closed(folder):
    if in_use(folder):
        raise UserError('Dynasty Warriors 5 is running. Close the game first.')


def data(game):
    """Where what the DLL reads lies: dw5ude in the game folder. A game that was put together by hand has it beside its program; the
    DLL and the launcher tell the two apart in the same way."""
    own = os.path.join(game, OWN)
    by_hand = os.path.exists(os.path.join(game, 'dw5english.dat')) and not os.path.exists(os.path.join(own, 'dw5english.dat'))
    return game if by_hand else own


def game_folder(path):
    path = os.path.abspath(path)
    if not os.path.isfile(os.path.join(path, EXE)):
        raise UserError('There is no "%s" in %s.' % (EXE, path))
    return path
