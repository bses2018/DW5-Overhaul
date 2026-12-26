"""Tests of everything in tools\\ that writes files, on small made-up games and discs in a folder of their own. No real game, save or
disc is touched.     python -I is not possible here (the tests import the tools beside them); run:  python tests\\test_tools.py"""
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import unittest.mock
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.join(os.path.dirname(HERE), 'tools')
sys.path.insert(0, TOOLS)
sys.dont_write_bytecode = True
ROOM = tempfile.mkdtemp(prefix='launcher_', dir=os.environ.get('DW5_TEST_ROOM') or None)
PIPE = os.path.join(ROOM, 'pipeline')
FACTS = {'exe': 4000, 'files': {'linkdata/LINKDATA.BIN': 10 * 2048, 'linkdata/LINKDATA.IDX': 16 + 16 * 10, 'linkdata/LINKBGM.BIN': 4096},
         'us': ['US disc', 'SLUS_211.53', 100, 3000], 'xl': ['XL disc', 'SLUS_212.99', 200, 5000]}
os.environ.update(DW5_FACTS=json.dumps(FACTS), DW5_PIPELINE=PIPE, DW5_PAYLOAD=os.path.join(ROOM, 'payload'))
import dw5_common as c      # noqa: E402
import dw5_hdmake           # noqa: E402
import dw5_hdpack           # noqa: E402
import dw5_install          # noqa: E402
import dw5_mods             # noqa: E402
import dw5_steam            # noqa: E402
import hdlayers             # noqa: E402
c.say = lambda *a, **k: None


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as h:
        h.write(data if isinstance(data, bytes) else data.encode())
    return path


def read(path):
    with open(path, 'rb') as h:
        return h.read()


def tree(root):
    return {os.path.relpath(os.path.join(b, f), root): read(os.path.join(b, f)) for b, _, fs in os.walk(root) for f in fs}


def iso(path, files):
    """A small ISO 9660 image: descriptor in sector 16, folder in 17, the files behind it."""
    at, rows, body = 18, b'', b''
    for name, size in files.items():
        n = name.encode() + b';1'
        size_ = 33 + len(n) + (len(n) + 1) % 2
        rows += (bytes([size_, 0]) + struct.pack('<I', at) + struct.pack('>I', at) + struct.pack('<I', size) + struct.pack('>I', size) + bytes(14) + bytes([len(n)]) + n).ljust(size_, b'\0')
        k = -(-size // 2048)
        body += os.urandom(8).ljust(k * 2048, b'x')
        at += k
    head = bytearray(2048)
    head[:6] = b'\1CD001'
    struct.pack_into('<I', head, 158, 17)
    struct.pack_into('<I', head, 166, 2048)
    return write(path, bytes(16 * 2048) + bytes(head) + rows.ljust(2048, b'\0') + body)


def archive(folder, name, parts):
    idx, big, at = b'', b'', 0
    for p in parts:
        n = -(-len(p) // 2048)
        idx += struct.pack('<4I', at, n, len(p), 0)
        big += p.ljust(n * 2048, b'\0')
        at += n
    write(os.path.join(folder, name + '.BIN'), big)
    write(os.path.join(folder, name + '.IDX'), b'SM4L' + struct.pack('<3I', len(parts), at, 0) + idx)


def entry(folder, name, i):
    idx = read(os.path.join(folder, 'linkdata', name + '.IDX'))
    s, _, n, _ = struct.unpack_from('<4I', idx, 16 + 16 * i)
    return read(os.path.join(folder, 'linkdata', name + '.BIN'))[s * 2048:][:n]


def dds(w=8, h=8, fill=b'a', four=b'DXT5', levels=1, cut=0):
    b = bytearray(128)
    b[:4] = b'DDS '
    struct.pack_into('<7I', b, 4, 124, 0, h, w, 0, 0, levels)
    b[84:88] = four
    n = sum(max(1, ((w >> k) + 3) // 4) * max(1, ((h >> k) + 3) // 4) * (8 if four == b'DXT1' else 16) for k in range(levels))
    return bytes(b) + (fill * n)[:n - cut]


def pipeline():
    """Stand-ins for the build tools: they note that they ran and write what the real ones would."""
    head = "import os,sys\nO=os.environ['DW5_OUT']; assert os.path.samefile(os.getcwd(),O)\ndef w(p,d):\n    p=os.path.join(O,p); os.makedirs(os.path.dirname(p),exist_ok=True); open(p,'wb').write(d)\nopen(os.path.join(O,'ran.txt'),'a').write(os.path.basename(sys.argv[0])+' '); print('hello')\n"
    for name, body in {
        'build_text.py': "w('entries/0001.bin',b'text1'); w('entries/0002.bin',b'text2')",
        'build_textures.py': "assert open('entries/0002.bin','rb').read()==b'text2'\nw('entries_tex/0002.bin',b'pic2'*2000); w('entries_tex/0003.bin',b'pic3')",
        'profiles.py': "w('entries_tex/0004.bin',b'profile')",
        'build_exe_text.py': "w('dw5english.dat',b'strings')",
        'modes/parts_build.py': "w('modes_out/parts/1.bin',b'p')", 'modes/editor_files.py': "w('modes_out/files/2.bin',b'p')",
        'modes/keyboard.py': "w(sys.argv[1],b'png')",
        'modes/mode_files.py': """if sys.argv[1]=='pack':
    import struct
    w(sys.argv[2]+'/LINKDAT2.BIN',b'M'*4096); w(sys.argv[2]+'/LINKDAT2.IDX',b'SM4L'+struct.pack('<3I',2,2,0)+struct.pack('<8I',0,1,2048,0,1,1,2048,0))""",
        'modes/bgm.py': "w(sys.argv[3]+'/LINKBGM.BIN',b'music'); w(sys.argv[3]+'/LINKBGM.IDX',b'i')",
        'modes/voices.py': "for l in('US','JP'):\n    for e in('BIN','IDX'): w(sys.argv[3]+'/'+l+'/LINKSE.'+e,b'voice')"}.items():
        write(os.path.join(PIPE, name), head + body + '\n')
    for name in ('dw5fmt.py lzp2.dll xl_exe.py overrides.json officer_names.json textures.py letters.py relabel.py title.py disc_art.py exe_english.tsv '
                 'exe_cells.tsv modes/iso.py modes/se_bank.py').split():
        write(os.path.join(PIPE, name), 'x')


class Base(unittest.TestCase):
    def setUp(self):
        self.room = tempfile.mkdtemp(dir=ROOM)
        self.game = os.path.join(self.room, 'Game \u4e2d')
        self.home = os.path.join(self.game, 'dw5ude')
        for f in dw5_install.TOP:
            write(os.path.join(self.game, f), f.encode() if f != c.EXE else b'E' * 4000)
        write(os.path.join(self.game, 'data', 'movie', 'a.bin'), 'movie')
        ld = os.path.join(self.game, 'linkdata')
        archive(ld, 'LINKDATA', [bytes([65 + i]) * 2000 for i in range(10)])
        write(os.path.join(ld, 'LINKBGM.BIN'), b'b' * 4096)
        write(os.path.join(ld, 'LINKBGM.IDX'), 'old')
        write(os.path.join(ld, 'LINKDAT2.BIN'), b'')
        write(os.path.join(ld, 'LINKDAT2.IDX'), b'')
        for l in ('us', 'jp'):
            for e in ('bin', 'idx'):
                write(os.path.join(ld, l, 'linkse.' + e), 'jingle')
        self.us = iso(os.path.join(self.game, 'us.iso'), {'SLUS_211.53': 50, 'LINKDATA.IDX': 100, 'LINKDATA.BIN': 3000})
        self.xl = iso(os.path.join(self.room, 'xl.iso'), {'SLUS_212.99': 50, 'LINKDATA.IDX': 200, 'LINKDATA.BIN': 5000})
        pipeline()
        write(os.path.join(ROOM, 'payload', 'dinput8.dll'), 'dw5ude dll one')
        write(os.path.join(ROOM, 'payload', 'dw5script.dat'), 'script')
        dw5_install.soundfile = lambda: True
        self.before = self.theirs()
        c._cancel.clear()

    def tearDown(self):
        self.assertEqual(self.before, self.theirs(), 'a file of the game changed')
        c._cancel.clear()

    def theirs(self):
        return {k: v for k, v in tree(self.game).items() if not k.startswith('dw5ude') and k != 'dinput8.dll'}

    def main(self, what, *more):
        return dw5_install.main([what, '--game', self.game, '--us', self.us, '--xl', self.xl, *more])

    def ran(self):
        p = os.path.join(self.home, 'build', 'ran.txt')
        return read(p).decode().split() if os.path.exists(p) else []


class Install(Base):
    def test_whole(self):
        r = self.main('run', '--keep-build')
        t = self.home
        self.assertEqual(r['skipped'], {})
        self.assertEqual(sorted(set(os.listdir(self.game)) - {k.split(os.sep)[0] for k in self.before}), ['dinput8.dll', 'dw5ude'])
        for i, want in ((0, b'A' * 2000), (1, b'text1'), (2, b'pic2' * 2000), (3, b'pic3'), (4, b'profile'), (9, b'J' * 2000)):
            self.assertEqual(entry(t, 'LINKDATA', i), want)
        self.assertEqual(os.stat(os.path.join(t, 'linkdata', 'LINKDATA.BIN')).st_nlink, 1)
        self.assertEqual(read(os.path.join(t, 'linkdata', 'us', 'linkse.bin')), b'voice')
        self.assertEqual(read(os.path.join(t, 'linkdata', 'LINKBGM.BIN')), b'music')
        self.assertEqual(read(os.path.join(t, 'dw5english.dat')), b'strings')
        self.assertEqual(read(os.path.join(self.game, 'dinput8.dll')), b'dw5ude dll one')
        self.assertEqual(c.read_json(dw5_install.marker(self.game))['status'], 'ready')

    def test_again_only_what_changed(self):
        self.main('run', '--keep-build')
        n = len(self.ran())
        write(os.path.join(self.home, 'dw5overhaul.ini'), 'mine')
        write(os.path.join(ROOM, 'payload', 'dinput8.dll'), 'dw5ude dll two')
        self.main('run', '--keep-build')
        self.assertEqual(len(self.ran()), n)
        self.assertEqual(read(os.path.join(self.game, 'dinput8.dll')), b'dw5ude dll two')
        self.assertEqual(read(os.path.join(self.home, 'dw5overhaul.ini')), b'mine')
        write(os.path.join(PIPE, 'overrides.json'), 'new words')
        self.main('run', '--keep-build')
        self.assertEqual(self.ran()[n:], ['build_text.py', 'build_textures.py', 'profiles.py'])

    def test_failure_then_on(self):
        write(os.path.join(PIPE, 'profiles.py'), 'import sys\nprint("this went wrong")\nsys.exit(3)')
        with self.assertRaisesRegex(c.UserError, 'this went wrong'):
            self.main('run')
        self.assertEqual(c.read_json(dw5_install.marker(self.game))['status'], 'building')
        self.assertFalse(os.path.exists(os.path.join(self.game, 'dinput8.dll')))
        pipeline()
        self.main('run', '--keep-build')
        self.assertEqual(self.ran()[:3], ['build_text.py', 'build_textures.py', 'profiles.py'])

    def test_failed_update_leaves_the_game(self):
        self.main('run')
        before = {k: v for k, v in tree(self.home).items() if k != 'install.json' and not k.startswith('build')}
        write(os.path.join(PIPE, 'build_text.py'), 'raise SystemExit("no")')
        with self.assertRaises(c.UserError):
            self.main('run')
        self.assertEqual({k: v for k, v in tree(self.home).items() if k != 'install.json' and not k.startswith('build')}, before)
        self.assertEqual(c.read_json(dw5_install.marker(self.game))['status'], 'ready')

    def test_cancel_stops_the_child(self):
        write(os.path.join(PIPE, 'build_textures.py'), "import os,time\nopen(os.path.join(os.environ['DW5_OUT'],'pid'),'w').write(str(os.getpid()))\ntime.sleep(60)")
        env = dict(os.environ)
        p = subprocess.Popen([sys.executable, os.path.join(TOOLS, 'dw5_install.py'), 'run', '--game', self.game, '--us', self.us, '--xl', self.xl, '--ipc'], stdin=subprocess.PIPE, stdout=subprocess.PIPE, env=env)
        pid = os.path.join(self.home, 'build', 'pid')
        for _ in range(200):
            if os.path.exists(pid) and read(pid):
                break
            time.sleep(0.05)
        t = time.monotonic()
        out, _ = p.communicate(b'cancel\n', timeout=20)
        self.assertLess(time.monotonic() - t, 5)
        self.assertEqual(p.returncode, 2)
        last = json.loads(out.decode().strip().splitlines()[-1])
        self.assertTrue(last['cancelled'])
        tasks = subprocess.run(['tasklist', '/FI', 'PID eq ' + read(pid).decode(), '/NH'], capture_output=True, text=True).stdout
        self.assertNotIn('python', tasks.lower())
        self.assertFalse(os.path.exists(os.path.join(self.game, 'dinput8.dll')))

    def test_parts_that_are_missing(self):
        real, dw5_install.soundfile = dw5_install.soundfile, lambda: False
        try:
            r = self.main('run')
        finally:
            dw5_install.soundfile = real
        self.assertEqual(sorted(r['skipped']), ['music'])
        self.assertFalse(os.path.exists(os.path.join(self.home, 'linkdata', 'LINKBGM.BIN')))      # the game takes its own
        self.assertFalse(os.path.exists(os.path.join(self.home, 'build')))
        pipeline()
        self.assertEqual(self.main('run')['skipped'], {})
        self.assertEqual(read(os.path.join(self.home, 'linkdata', 'LINKBGM.BIN')), b'music')

    def test_uninstall(self):
        with self.assertRaisesRegex(c.UserError, 'nothing'):
            self.main('remove')
        self.main('run', '--keep-build')
        write(os.path.join(self.home, 'mods', 'A', 'mod.json'), '{}')
        self.main('remove')
        self.assertEqual(self.before, tree(self.game))
        self.main('run')
        write(os.path.join(self.game, 'dinput8.dll'), 'of another mod')
        self.main('remove')
        self.assertEqual(read(os.path.join(self.game, 'dinput8.dll')), b'of another mod')
        self.assertFalse(os.path.exists(self.home))
        os.remove(os.path.join(self.game, 'dinput8.dll'))

    def test_uninstall_while_it_runs(self):
        self.main('run')
        real, c.need_closed = c.need_closed, lambda g: (_ for _ in ()).throw(c.UserError('running'))
        before = tree(self.game)
        try:
            with self.assertRaisesRegex(c.UserError, 'running'):
                self.main('remove')
        finally:
            c.need_closed = real
        self.assertEqual(before, tree(self.game))

    def test_put_together_by_hand(self):
        write(os.path.join(self.room, 'hand', 'dw5english.dat'), 'x')
        h = os.path.join(self.room, 'hand')
        self.assertEqual(c.data(h), h)
        write(os.path.join(h, 'dw5ude', 'dw5english.dat'), 'x')
        self.assertEqual(c.data(h), os.path.join(h, 'dw5ude'))
        self.assertEqual(c.data(self.game), self.home)

    def problems(self, **kw):
        a = dict(game=self.game, us=self.us, xl=self.xl)
        a.update(kw)
        r = dw5_install.main(['check'] + [x for k, v in a.items() for x in ('--' + k, v)])
        return {x['id']: x['text'] for x in r['rows'] if not x['ok']}

    def test_checks(self):
        self.assertEqual(self.problems(), {})
        self.assertIn('Here belongs', self.problems(us=self.xl)['us'])
        for data, word in ((b'CISO' + bytes(40), 'CSO'), (b'MComprHD' + bytes(40), 'CHD'), (b'\0' + b'\xff' * 10 + b'\0' + bytes(40), 'raw'),
                           (bytes(40), 'not a disc'), (b'', 'not a disc')):
            self.assertIn(word, self.problems(xl=write(os.path.join(self.room, 'bad.iso'), data))['xl'])
        cut = write(os.path.join(self.room, 'cut.iso'), read(self.xl)[:-3000])
        self.assertIn('cut off', self.problems(xl=cut)['xl'])
        self.assertIn('another disc', self.problems(xl=iso(os.path.join(self.room, 'o.iso'), {'SLES_500.00': 5}))['xl'])
        self.assertIn('another edition', self.problems(xl=iso(os.path.join(self.room, 'e.iso'), {'SLUS_212.99': 5}))['xl'])
        self.assertIn('no "', self.problems(game=self.room)['game'])
        write(os.path.join(self.game, 'dinput8.dll'), 'of another mod')
        self.assertIn('another mod', self.problems()['target'])
        with self.assertRaises(c.UserError):
            self.main('run')
        self.assertEqual(read(os.path.join(self.game, 'dinput8.dll')), b'of another mod')
        self.assertFalse(os.path.exists(self.home))
        os.remove(os.path.join(self.game, 'dinput8.dll'))
        write(self.home, 'a file with our name')
        self.assertIn('something else', self.problems()['target'])
        os.remove(self.home)
        real, tempfile.TemporaryFile = tempfile.TemporaryFile, lambda **k: (_ for _ in ()).throw(PermissionError())
        try:
            self.assertIn('Program Files', self.problems()['target'])
        finally:
            tempfile.TemporaryFile = real
        self.assertEqual(dw5_install.main(['find', '--game', self.game]), {'us': self.us, 'xl': ''})

    def test_mods_survive_an_update(self):
        self.main('run', '--keep-build')
        m = os.path.join(self.home, 'mods', 'A')
        write(os.path.join(m, 'mod.json'), '{"name":"A"}')
        write(os.path.join(m, 'entries', '5.bin'), b'mod5')
        dw5_mods.put(self.game, ['A'], ['A'])
        dw5_mods.apply(self.game)
        n = len(self.ran())
        self.main('run', '--keep-build')            # nothing to build, the mod stays
        self.assertEqual(len(self.ran()), n)
        self.assertEqual(entry(self.home, 'LINKDATA', 5), b'mod5')
        write(os.path.join(PIPE, 'overrides.json'), 'newer')
        self.main('run', '--keep-build')            # a new data file, the mod comes back into it
        self.assertEqual(entry(self.home, 'LINKDATA', 5), b'mod5')
        self.assertEqual(entry(self.home, 'LINKDATA', 1), b'text1')


class Installed(Base):
    def setUp(self):
        super().setUp()
        self.main('run')
        self.hd = os.path.join(self.home, 'hd')
        self.shared = os.path.join(self.room, 'shared')     # like EnglishPatch\build\hd: linked into the game
        write(os.path.join(self.shared, '00000001_64x64.dds'), dds(fill=b'o'))
        os.makedirs(self.hd)
        os.link(os.path.join(self.shared, '00000001_64x64.dds'), os.path.join(self.hd, '00000001_64x64.dds'))

    def tearDown(self):
        self.assertEqual(read(os.path.join(self.shared, '00000001_64x64.dds')), dds(fill=b'o'), 'a shared picture changed')
        super().tearDown()

    def shown(self):
        return {f: read(os.path.join(self.hd, f))[128:129] for f in sorted(os.listdir(self.hd))}


def makers():
    """Stand-ins for pipeline\\hd_*.py: what they have to make stands in count.json; BREAK (environment) stops one of them half way."""
    head = """import json,os,sys,time
R=os.environ['DW5_HD']; me=os.path.basename(sys.argv[0])
def tell(**k): print('@'+json.dumps(k),flush=True)
def names(f):
    try: return set(open(os.path.join(R,f)).read().split())
    except OSError: return set()
def make(d,fill,want):
    os.makedirs(os.path.join(R,d),exist_ok=True); P=json.load(open(os.path.join(R,'count.json')))['pictures']
    todo=[n for n,w in P.items() if w[0] in want and not os.path.exists(os.path.join(R,d,n+'.dds')) and n not in names('failed.txt')]
    open(os.path.join(R,'ran.txt'),'a').write('%s %s %d\\n'%(me,','.join(want),len(todo)))
    tell(group=want[0].replace('empires ',''),pictures=len(todo)); tell(work='write',seconds=.01,mp=1); tell(card='start',mp=len(todo),of=len(todo),model='realesrgan-x4plus',tile=0,level='high')
    for i,n in enumerate(todo):
        if os.environ.get('BREAK')==me and i==1: tell(state='broken',text='vkAllocateMemory failed -2'); sys.exit(1)
        if os.environ.get('SLOW'): time.sleep(.3)
        if n in os.environ.get('LOST','').split(): open(os.path.join(R,'failed.txt'),'a').write(n+chr(10)); continue
        w,h=map(int,n.split('_')[1].split('x')); b=bytearray(128); b[:4]=b'DDS '
        import struct; struct.pack_into('<7I',b,4,124,0,h,w,0,0,1); b[84:88]=b'DXT5'
        q=os.path.join(R,d,n+'.dds'); open(q+'.new','wb').write(bytes(b)+fill*(w*h)); os.replace(q+'.new',q)
        tell(up=i+1,of=len(todo),model='realesrgan-x4plus',seconds=.1)
    tell(card='end',mp=len(todo),seconds=.2,model='realesrgan-x4plus'); tell(work='finish',seconds=.01,mp=1,made=len(todo),group=want[0])
"""
    for name, body in {
        'hd_count.py': """assert os.path.isfile(os.path.join(os.environ['DW5_OUT'],'entries_tex','0002.bin')) and not os.path.exists(os.path.join(os.environ['DW5_OUT'],'entries_tex','0005.bin'))
P={'00000001_64x64':['labels',1,16512],'00000002_64x64':['labels',1,16512],'00000003_128x128':['small portraits',1,65664],'00000004_64x64':['destiny',1,16512],
   '00000005_64x64':['menus',1,16512],'00000006_64x64':['officers',1,16512],'00000007_64x64':['officers',1,16512],'00000008_64x64':['soldiers',1,16512],'00000009_64x64':['stages',1,16512]}
if len(sys.argv)>2: P['0000000a_64x64']=['empires people',1,16512]
open(os.path.join(R,'redrawn.txt'),'w').write('00000001_64x64 00000002_64x64 00000003_128x128 00000004_64x64')
json.dump({'key':[1,2,os.environ['DW5_HD_KEY']],'empires':5 if len(sys.argv)>2 else None,'pictures':P},open(os.path.join(R,'count.json'),'w')); tell(done='count')""",
        'hd_labels.py': "make('hd',b'l',['labels'])", 'hd_portraits.py': "make('hd',b's',['small portraits'])", 'modes/hd_modes.py': "make('hd',b'd',['destiny'])",
        'hd_world.py': "for g in sys.argv[3:]: make('hd_pack',b'w',[g])", 'hd_empires.py': "for g in sys.argv[3:]: make('hd_empires',b'e',['empires '+g])"}.items():
        write(os.path.join(PIPE, name), head + body + '\n')


STAND_IN = write(os.path.join(ROOM, 'upscaler', 'realesrgan-ncnn-vulkan.cmd'), '@"%s" "%s" %%*\r\n' % (sys.executable, os.path.join(HERE, 'stand_in_upscaler.py')))


class HdMake(Installed):
    """The HD pack made on this PC: dw5_hdmake.py with stand-ins for the makers and the upscaler."""

    def setUp(self):
        super().setUp()
        makers()
        self.calls = os.path.join(self.room, 'calls.txt')
        self.env = {'DW5_UPSCALER': STAND_IN, 'DW5_CARD': '[["Card",2,8000000000]]', 'CALLS': self.calls, 'DW5_PROBE_SECONDS': '.05'}
        self.old = dict(os.environ)
        os.environ.update(self.env)
        self.at = dw5_hdmake.home(self.game)

    def tearDown(self):
        os.environ.clear()
        os.environ.update(self.old)
        super().tearDown()

    def do(self, what, *more):
        return dw5_hdmake.main([what, '--game', self.game, *more])

    def ran(self):
        p = os.path.join(self.at, 'ran.txt')
        return [x for x in read(p).decode().splitlines()] if os.path.exists(p) else []

    def prepared(self):
        s = self.do('prepare')['status']
        self.assertTrue(s['ready'])
        return s

    def port(self):
        p = os.path.join(self.room, 'Port')
        for n in ('LINKDATA', 'LINKDAT2'):
            for e in ('.BIN', '.IDX'):
                write(os.path.join(p, 'dw5e-data', 'game', 'files', n + e), 'x')
        return p

    def test_whole(self):
        self.assertFalse(self.do('status')['counted'])
        s = self.prepared()
        self.assertEqual([(x['id'], x['count'], x['left']) for x in s['categories']], [('menus', 3, 3), ('portraits', 1, 1), ('destiny', 1, 1), ('characters', 3, 3), ('stages', 1, 1)])
        self.assertTrue(all(x['seconds'][l] > 0 for x in s['categories'] for l in ('low', 'normal', 'high')))
        r = self.do('run', '--choose', 'menus,portraits,destiny,characters,stages')
        self.assertEqual((r['made'], r['failed'], r['waiting']), (9, 0, False))
        self.assertEqual(self.shown(), {'0000000%d_%s.dds' % (i, '128x128' if i == 3 else '64x64'): b'llsdwwwww'[i - 1:i] for i in range(1, 10)})
        self.assertEqual([x.split()[0] for x in self.ran()], ['hd_labels.py', 'hd_world.py', 'hd_portraits.py', 'hd_modes.py', 'hd_world.py', 'hd_world.py', 'hd_world.py'])
        self.assertTrue(os.path.samefile(os.path.join(self.at, 'hd', '00000001_64x64.dds'), os.path.join(self.hd, '00000001_64x64.dds')))
        self.assertFalse(self.do('status')['active'])
        n = len(self.ran())
        self.do('run', '--choose', 'menus,stages')              # nothing is made twice
        self.assertEqual(len(self.ran()), n)

    def test_the_bar_never_goes_back(self):
        from unittest import mock
        self.prepared()
        m = dw5_hdmake.Maker(self.game)
        jobs = [j for j in m.jobs() if j.maker == 'world'][:2]
        said = []
        with mock.patch.object(dw5_hdmake.c, 'say', lambda kind, **kw: said.append((kw['done'], kw['pictures']))):
            course = dw5_hdmake.Course(jobs, self.at)
            course.begin(jobs[0])
            all_ = {j.group: sum(j.mp.values()) for j in jobs}
            for j in jobs:
                mp = all_[j.group]
                course.on({'group': j.group, 'pictures': j.left})
                course.on({'card': 'start', 'mp': mp, 'of': mp, 'model': dw5_hdmake.GOOD, 'tile': 0, 'level': 'low'})
                course.on({'up': mp * .5, 'of': mp, 'model': dw5_hdmake.GOOD, 'seconds': 1})
                course.on({'card': 'end', 'mp': mp * .5, 'seconds': 1, 'model': dw5_hdmake.GOOD})       # paused; then the other half
                course.on({'card': 'start', 'mp': mp * .5, 'of': mp, 'model': dw5_hdmake.GOOD, 'tile': 0, 'level': 'normal'})
                course.on({'up': mp * .5, 'of': mp * .5, 'model': dw5_hdmake.GOOD, 'seconds': 1})
                course.on({'card': 'end', 'mp': mp * .5, 'seconds': 1, 'model': dw5_hdmake.GOOD})
                course.on({'work': 'write', 'seconds': 0, 'mp': mp})
                course.on({'work': 'finish', 'seconds': 1, 'mp': mp, 'made': j.left, 'group': j.group})
        self.assertEqual(said, sorted(said))
        self.assertEqual([x[1] for x in said], sorted(x[1] for x in said))
        self.assertEqual(said[-1][1], course.all)

    def test_the_outlines_count_as_part_of_the_labels(self):
        from unittest import mock
        self.prepared()
        for stopped in (False, True):                           # the second: a run that has only the outlines left to do
            job = next(j for j in dw5_hdmake.Maker(self.game).jobs() if j.maker == 'labels')
            said = []
            with self.subTest(stopped=stopped), mock.patch.object(dw5_hdmake.c, 'say', lambda kind, **kw: said.append((kw['done'], kw['inside'], kw['left']))):
                course = dw5_hdmake.Course([job], self.at)
                course.begin(job)
                course.on({'group': 'labels'})
                if not stopped:
                    course.on({'work': 'letters', 'part': 1})
                    course.on({'work': 'collect', 'part': 1, 'inside': 0})
                    course.on({'work': 'lay', 'part': .5, 'inside': .25})
                    course.on({'work': 'lay', 'part': 1, 'inside': .5})
                    self.assertEqual(said[-1][1], 1)            # one of the two waits for its outline
                before = 0 if stopped else .5
                course.on({'work': 'outline', 'part': 0, 'inside': before})
                self.assertEqual(sum(job.mp.values()), sum(job.done.values()))
                self.assertLess(said[-1][0], 90000)
                course.on({'work': 'outline', 'part': .5, 'inside': before + (1 - before) * .5})
                course.on({'work': 'outline', 'part': 1, 'inside': 1})
                self.assertEqual((said[-1][1], said[-1][2]), (2, 0))
                self.assertEqual(said, sorted(said, key=lambda x: x[:2]))

    def test_what_a_stopped_run_made_comes_into_the_game(self):
        self.prepared()
        self.do('run', '--choose', 'menus')
        with self.assertRaises(c.UserError), unittest.mock.patch.object(dw5_hdmake.Maker, 'call', side_effect=c.UserError('x')):
            self.do('run', '--choose', 'stages')
        s = self.do('status')
        self.assertTrue(s['waiting'] and s['active'])           # the launcher answers this with "show"
        self.do('show')
        s = self.do('status')
        self.assertTrue(not s['waiting'] and s['active'])

    def test_out_of_the_game_and_away(self):
        self.prepared()
        self.do('run', '--choose', 'menus')
        self.assertEqual(len(self.shown()), 3)
        self.do('hide')
        self.assertEqual(self.shown(), {'00000001_64x64.dds': b'o'})
        self.assertEqual(self.do('status')['made'], 3)
        self.do('run', '--choose', 'stages')                    # stays out of it
        self.assertEqual(self.shown(), {'00000001_64x64.dds': b'o'})
        self.do('show')
        self.assertEqual(self.shown()['00000009_64x64.dds'], b'w')
        self.do('delete')
        self.assertEqual(self.shown(), {'00000001_64x64.dds': b'o'})
        self.assertFalse(os.path.exists(self.at))

    def test_an_imported_pack_lies_over_it_and_destroys_nothing(self):
        self.prepared()
        self.do('run', '--choose', 'menus')
        p = write(os.path.join(self.room, 'p', '00000001_64x64.dds'), dds(fill=b'p'))
        dw5_hdpack.take(os.path.dirname(p), self.game)
        self.assertEqual(self.shown(), {'00000001_64x64.dds': b'p', '00000002_64x64.dds': b'l', '00000005_64x64.dds': b'w'})
        dw5_hdpack.remove(self.game)
        self.assertEqual(self.shown()['00000001_64x64.dds'], b'l')

    def test_empires(self):
        self.prepared()
        p = self.port()
        self.assertTrue(self.do('status', '--port', p)['changed'])          # came later: count again
        s = self.do('prepare', '--port', p)['status']
        self.assertEqual(s['categories'][-1]['id'], 'empires')
        self.do('run', '--port', p, '--choose', 'empires')
        self.assertEqual(os.listdir(os.path.join(self.home, 'hd_empires')), ['0000000a_64x64.dds'])
        self.assertEqual(self.shown(), {'00000001_64x64.dds': b'o'})

    def test_broken_then_on(self):
        self.prepared()
        os.environ['BREAK'] = 'hd_world.py'
        with self.assertRaisesRegex(c.UserError, 'ran out of memory'):
            self.do('run', '--choose', 'menus,characters')
        # the menus have one plain picture: it is finished; of the characters one is
        s = self.do('status')
        self.assertTrue(s['active'])
        self.assertEqual({x['id']: x['left'] for x in s['categories']}, {'menus': 0, 'portraits': 1, 'destiny': 1, 'characters': 2, 'stages': 1})
        self.assertEqual(s['chosen'], ['menus', 'characters'])
        self.assertEqual(self.shown()['00000005_64x64.dds'], b'w')          # the finished category is in the game
        del os.environ['BREAK']
        self.do('run', '--choose', 'menus,characters')
        self.assertEqual(self.ran()[-2:], ['hd_world.py officers 1', 'hd_world.py soldiers 1'])

    def test_failed_pictures_do_not_hold_it_up(self):
        self.prepared()
        os.environ['LOST'] = '00000006_64x64'
        r = self.do('run', '--choose', 'characters')
        self.assertEqual(r['failed'], 1)
        s = {x['id']: x for x in r['status']['categories']}['characters']
        self.assertEqual((s['left'], s['failed']), (0, 1))
        del os.environ['LOST']
        # pressed again: they get another chance
        os.remove(os.path.join(self.at, 'failed.txt'))
        self.assertEqual({x['id']: x['left'] for x in self.do('status')['categories']}['characters'], 1)

    def test_while_the_game_runs(self):
        self.prepared()
        real, c.in_use = c.in_use, lambda *_: True
        try:
            r = self.do('run', '--choose', 'stages')
            self.assertTrue(r['waiting'])
            self.assertEqual(self.shown(), {'00000001_64x64.dds': b'o'})
            with self.assertRaisesRegex(c.UserError, 'running'):
                self.do('show')
        finally:
            c.in_use = real
        self.do('show')
        self.assertEqual(self.shown()['00000009_64x64.dds'], b'w')
        self.assertFalse(self.do('status')['waiting'])

    def test_stop(self):
        self.prepared()
        p = subprocess.Popen([sys.executable, os.path.join(TOOLS, 'dw5_hdmake.py'), 'run', '--game', self.game, '--choose', 'characters', '--ipc'], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                             env=dict(os.environ, SLOW='1'))
        for _ in range(200):
            if len(hdlayers.names(os.path.join(self.at, 'hd_pack'))) == 1:
                break
            time.sleep(.02)
        out, _ = p.communicate(b'cancel\n', timeout=20)
        self.assertEqual(p.returncode, 2)
        said = [json.loads(x) for x in out.decode().splitlines()]
        self.assertTrue(said[-1]['cancelled'])
        moves = [x for x in said if x['type'] == 'progress']
        self.assertTrue(moves and all(x['left'] >= 0 and x['of'] == 3 for x in moves))
        self.assertEqual([x['done'] for x in moves], sorted(x['done'] for x in moves))
        s = self.do('status')
        self.assertTrue(s['active'])
        self.assertGreaterEqual({x['id']: x['left'] for x in s['categories']}['characters'], 1)
        self.do('run', '--choose', 'characters')
        self.assertEqual({x['id']: x['left'] for x in self.do('status')['categories']}['characters'], 0)

    def test_another_build_of_the_game(self):
        self.prepared()
        self.do('run', '--choose', 'menus,stages')
        write(os.path.join(PIPE, 'build_textures.py'), read(os.path.join(PIPE, 'build_textures.py')).replace(b'pic3', b'new3'))
        self.main('run')
        self.assertEqual(len(self.shown()), 4)                              # the pictures are still there
        self.assertTrue(self.do('status')['changed'])
        with self.assertRaisesRegex(c.UserError, 'counted'):
            self.do('run', '--choose', 'menus')
        write(os.path.join(PIPE, 'hd_count.py'), read(os.path.join(PIPE, 'hd_count.py')).replace(b'00000009_64x64', b'0000000b_64x64'))
        s = {x['id']: x['left'] for x in self.prepared()['categories']}
        self.assertEqual((s['menus'], s['stages']), (0, 1))
        self.assertFalse(os.path.exists(os.path.join(self.at, 'hd_pack', '00000009_64x64.dds')))
        self.assertEqual(read(os.path.join(self.at, 'parts', 'entries_tex', '0003.bin')), b'new3')

    def test_what_is_missing(self):
        for env, word in (({'DW5_CARD': 'null'}, 'Vulkan is missing'), ({'DW5_CARD': '[["llvmpipe",4,0]]'}, 'No graphics card'), ({'MODE': 'never:invalid gpu device'}, 'no usable graphics card'),
                          ({'MODE': 'never:something'}, 'stopped with an error: .*something')):
            with self.subTest(word), self.assertRaisesRegex(c.UserError, word):
                os.environ.update({**self.env, 'MODE': '', **env})
                self.do('prepare')
        os.environ.update({**self.env, 'MODE': ''})
        os.rename(self.xl, self.xl + 'x')
        with self.assertRaisesRegex(c.UserError, 'XL disc is needed'):
            self.do('prepare')
        os.rename(self.xl + 'x', self.xl)
        self.prepared()
        real, c.free_space = c.free_space, lambda *_: 3.05e9
        try:
            with self.assertRaisesRegex(c.UserError, 'not enough space'):
                self.do('run', '--choose', 'menus')
        finally:
            c.free_space = real

    def test_the_size_of_the_pieces_follows_the_card(self):
        os.environ['MODE'] = 'memory:64'
        self.prepared()
        d = c.read_json(os.path.join(self.at, 'card.json'))
        self.assertEqual(d['tile'], 64)
        self.assertGreater(d['rates']['realesrgan-x4plus'], 0)


class HdRun(unittest.TestCase):
    """pipeline\\hd_run.py: the run of the upscaler with what can go wrong in it."""

    def setUp(self):
        from PIL import Image
        self.room = tempfile.mkdtemp(dir=ROOM)
        self.src, self.out, self.calls = (os.path.join(self.room, x) for x in ('in', 'up', 'calls.txt'))
        os.makedirs(self.src), os.makedirs(self.out)
        for i in range(4):
            Image.new('RGB', (24, 16), (90, 120, 40 * i)).save(os.path.join(self.src, '%d.png' % i))
        self.control = write(os.path.join(self.room, 'control.json'), '{"level":"high"}')

    def go(self, mode='', **env):
        code = ("import sys,json; sys.path.insert(0,sys.argv[1]); import hd_run as R\nif __name__=='__main__':\n    left,said=R.upscale(*sys.argv[2:5]); print('LEFT',json.dumps(left))")
        e = dict(os.environ, DW5_HD=self.room, DW5_HD_JSON='1', DW5_HD_CONTROL=self.control, CALLS=self.calls, MODE=mode, **env)
        return subprocess.Popen([sys.executable, '-c', code, os.path.join(os.path.dirname(TOOLS), 'pipeline'), STAND_IN, self.src, self.out], env=e, stdout=subprocess.PIPE, text=True)

    def ends(self, p):
        out, _ = p.communicate(timeout=60)
        return out, json.loads(out[out.index('LEFT') + 5:]), [x.split() for x in read(self.calls).decode().splitlines()]

    def test_all(self):
        out, left, calls = self.ends(self.go())
        self.assertEqual((left, len(calls), calls[0][2], os.listdir(self.src), len(os.listdir(self.out))), ([], 1, '4:2:6', [], 4))

    def test_out_of_memory(self):
        from PIL import Image
        out, left, calls = self.ends(self.go('memory:64'))
        self.assertEqual((left, [x[1] for x in calls]), ([], ['0', '128', '64']))
        for i in range(4):
            self.assertEqual(Image.open(os.path.join(self.out, '%d.png' % i)).getpixel((40, 30)), (90, 120, 40 * i))
        self.assertEqual(c.read_json(os.path.join(self.room, 'card.json'))['tile'], 64)          # the next helping begins with it
        self.assertEqual(self.ends(self.go('never:vkAllocateMemory failed')) [1], [])

    def test_half_written(self):
        out, left, calls = self.ends(self.go('half'))
        self.assertEqual((left, len(os.listdir(self.out))), ([], 4))
        self.assertGreater(len(calls), 1)

    def test_nothing_works(self):
        out, left, calls = self.ends(self.go('never:invalid gpu device'))
        self.assertEqual((len(left), len(os.listdir(self.src))), (4, 4))

    def test_pause(self):
        p = self.go('slow')
        for _ in range(200):
            if len(os.listdir(self.out)) == 2:
                break
            time.sleep(.02)
        write(self.control, '{"level":"low","pause":true}')
        time.sleep(1.5)
        n = len(os.listdir(self.out))
        time.sleep(1)
        self.assertEqual(n, len(os.listdir(self.out)))              # it stands still at once
        self.assertLess(n, 4)
        write(self.control, '{"level":"low","pause":false}')
        out, left, calls = self.ends(p)
        self.assertEqual((left, len(calls), calls[1][2]), ([], 2, '1:1:1'))      # and the new level counts
        self.assertIn('"paused"', out)


class HdPack(Installed):
    def pack(self, files, kind='zip', name='p.zip'):
        p = os.path.join(self.room, name)
        if kind == 'zip':
            with zipfile.ZipFile(p, 'w', zipfile.ZIP_DEFLATED) as z:
                for n, d in files.items():
                    z.writestr(n, d)
            return p
        for n, d in files.items():
            write(os.path.join(p, n), d)
        return p

    GOOD = {'hd/00000001_64x64.dds': dds(fill=b'p'), 'hd/0000000A_64x32.dds': dds(16, 8, b'p', levels=3), 'pack.json': '{"format":1,"game":"dw5sp","name":"Big"}'}

    def test_import_and_remove(self):
        for kind, name in (('zip', 'p.zip'), ('folder', 'p')):
            with self.subTest(kind):
                p = self.pack(self.GOOD, kind, name)
                i = dw5_hdpack.inspect(p, self.game)
                self.assertEqual((i['count'], i['replaces'], i['info']['name'], i['bad_count']), (2, 1, 'Big', 0))
                r = dw5_hdpack.take(p, self.game)
                self.assertEqual(self.shown(), {'00000001_64x64.dds': b'p', '0000000a_64x32.dds': b'p'})
                self.assertEqual((r['status']['count'], r['status']['own']), (2, 1))
                dw5_hdpack.remove(self.game)
                self.assertEqual(self.shown(), {'00000001_64x64.dds': b'o'})
                self.assertFalse(dw5_hdpack.status(self.game)['installed'])

    def both(self):
        e = os.path.join(self.home, 'hd_empires')
        return self.shown(), {f: read(os.path.join(e, f))[128:129] for f in sorted(os.listdir(e))} if os.path.isdir(e) else {}

    OURS = {'00000001_64x64.dds': b'o'}

    def test_two_folders(self):
        """hd for both games, hd_empires for Empires; the same name may be in both."""
        files = {'hd/00000001_64x64.dds': dds(fill=b'p'), 'hd_empires/00000001_64x64.dds': dds(fill=b'e'), 'Hd_Empires/0000000C_64x64.dds': dds(four=b'DXT1', fill=b'e'),
                 'hd_empires/0000000d_64x64.dds': dds(6, 6), 'pack.json': '{"name":"Both"}'}
        for around in ('', 'My pack/'):
            for kind in ('zip', 'folder'):
                with self.subTest((around, kind)):
                    p = self.pack({around + n: d for n, d in files.items()}, kind, 'both' + around[:2] + ('.zip' if kind == 'zip' else ''))
                    i = dw5_hdpack.inspect(p, self.game)
                    self.assertEqual((i['count'], i['empires'], i['replaces'], i['bad_count'], i['info']['name']), (3, 2, 1, 1, 'Both'))
                    self.assertIn('multiple of 4', i['bad'][0])
                    s = dw5_hdpack.take(p, self.game)['status']
                    self.assertEqual((s['count'], s['empires'], s['own'], s['empires_info']), (3, 2, 1, {}))
                    self.assertEqual(self.both(), ({'00000001_64x64.dds': b'p'}, {'00000001_64x64.dds': b'e', '0000000c_64x64.dds': b'e'}))
                    if kind == 'folder':
                        self.assertTrue(os.path.samefile(os.path.join(p, around, 'hd_empires', '00000001_64x64.dds'), os.path.join(self.home, 'hd_empires', '00000001_64x64.dds')))
                    dw5_hdpack.remove(self.game)
                    self.assertEqual(self.both(), (self.OURS, {}))
                    self.assertFalse(os.path.exists(os.path.join(self.home, 'hd_empires')))
                    self.assertFalse(dw5_hdpack.status(self.game)['installed'])

    def test_only_one_of_the_two(self):
        e = {'hd_empires/0000000e_64x64.dds': dds(fill=b'e'), 'pack.json': '{"name":"E"}'}
        p = self.pack(e, 'folder', 'only')
        for source in (self.pack(e, name='e.zip'), p, os.path.join(p, 'hd_empires')):     # the last: the folder itself was chosen
            with self.subTest(source):
                s = dw5_hdpack.take(source, self.game)['status']
                self.assertEqual((s['installed'], s['count'], s['empires']), (True, 1, 1))
                self.assertEqual(self.both(), (self.OURS, {'0000000e_64x64.dds': b'e'}))
                dw5_hdpack.remove(self.game)
        # one after the other: each leaves the other's half alone
        dw5_hdpack.take(p, self.game)
        s = dw5_hdpack.take(self.pack(self.GOOD), self.game)['status']
        self.assertEqual((s['count'], s['info']['name'], s['empires_info']['name']), (3, 'Big', 'E'))
        self.assertEqual(self.both(), ({'00000001_64x64.dds': b'p', '0000000a_64x32.dds': b'p'}, {'0000000e_64x64.dds': b'e'}))
        dw5_hdpack.take(self.pack({'hd_empires/0000000f_64x64.dds': dds(fill=b'f')}, name='f.zip'), self.game)
        self.assertEqual(self.both()[1], {'0000000f_64x64.dds': b'f'})
        self.assertEqual(len(self.both()[0]), 2)
        dw5_hdpack.remove(self.game)
        self.assertEqual(self.both(), (self.OURS, {}))

    def test_empires_pictures_of_others_stay(self):
        write(os.path.join(self.home, 'hd_empires', '0000000e_64x64.dds'), dds(fill=b'm'))
        write(os.path.join(self.home, 'hd_empires', 'note.txt'), 'x')
        dw5_hdpack.take(self.pack({'hd_empires/0000000e_64x64.dds': dds(fill=b'e')}, name='e.zip'), self.game)
        self.assertEqual(self.both()[1]['0000000e_64x64.dds'], b'e')
        dw5_hdpack.remove(self.game)
        self.assertEqual(self.both()[1]['0000000e_64x64.dds'], b'm')
        self.assertTrue(os.path.exists(os.path.join(self.home, 'hd_empires', 'note.txt')))

    def test_two_folders_stopped_anywhere(self):
        p = self.pack({**self.GOOD, 'hd_empires/0000000e_64x64.dds': dds(fill=b'e'), 'hd_empires/0000000f_64x64.dds': dds(fill=b'e')}, 'folder', 'st')
        real, last = c.place, 0
        for stop in range(1, 20):
            n = [0]

            def place(*a, **k):
                n[0] += 1
                if n[0] == stop:
                    raise RuntimeError('power cut')
                return real(*a, **k)
            c.place = place
            try:
                dw5_hdpack.take(p, self.game)
            except RuntimeError:
                last = stop
            finally:
                c.place = real
            dw5_hdpack.remove(self.game)
            self.assertEqual(self.both(), (self.OURS, {}), stop)
        self.assertGreater(last, 7)

    def test_the_pack_is_what_lies_in_hd_already(self):
        """hd holds second names of the very files that are imported: they still have to be there after the pack is gone."""
        r = dw5_hdpack.take(self.shared, self.game)
        self.assertEqual(r['status']['own'], 1)
        dw5_hdpack.remove(self.game)
        self.assertEqual(self.shown(), {'00000001_64x64.dds': b'o'})

    def test_new_pack_replaces_the_old(self):
        dw5_hdpack.take(self.pack(self.GOOD), self.game)
        dw5_hdpack.take(self.pack({'0000000b_64x64.dds': dds(fill=b'q')}, name='q.zip'), self.game)
        self.assertEqual(self.shown(), {'00000001_64x64.dds': b'o', '0000000b_64x64.dds': b'q'})

    def test_own_picture_changed_meanwhile(self):
        dw5_hdpack.take(self.pack(self.GOOD), self.game)
        f = os.path.join(self.hd, '00000001_64x64.dds')     # a new picture of ours takes the pack's place in hd
        os.remove(f)
        write(f, dds(16, 16, fill=b'n'))
        dw5_hdpack.remove(self.game)
        self.assertEqual(self.shown(), {'00000001_64x64.dds': b'n'})

    def test_cut_off_exchange(self):
        dw5_hdpack.take(self.pack(self.GOOD), self.game)
        pack = hdlayers.folder(self.game, 'pack')
        os.rename(pack, pack + '.old')              # stopped between the two renames
        self.assertEqual(hdlayers.reconcile(self.game), 2)
        self.assertEqual(self.shown()['0000000a_64x32.dds'], b'p')

    def test_stopped_anywhere(self):
        """The exchange is broken off at every file operation in turn; running reconcile again always gives a whole state."""
        p = self.pack(self.GOOD)
        real = c.place
        for stop in range(1, 6):
            with self.subTest(stop):
                n = [0]

                def place(*a, **k):
                    n[0] += 1
                    if n[0] == stop:
                        raise RuntimeError('power cut')
                    return real(*a, **k)
                c.place = place
                try:
                    dw5_hdpack.take(p, self.game)
                except RuntimeError:
                    pass
                finally:
                    c.place = real
                hdlayers.reconcile(self.game)
                dw5_hdpack.remove(self.game)
                self.assertEqual(self.shown(), {'00000001_64x64.dds': b'o'})

    def test_hostile(self):
        before = tree(self.game)
        ok = {'00000002_64x64.dds': dds()}
        cases = {'../x.dds': 'lead outside', '/abs.dds': 'lead outside', 'C:/x.dds': 'lead outside', 'a/../../x.dds': 'lead outside', 'hd/CON': 'lead outside',
                 'hd/x.dds.': 'lead outside', 'hd/a:b.dds': 'lead outside'}
        for n, word in cases.items():
            with self.subTest(n), self.assertRaisesRegex(c.UserError, word):
                dw5_hdpack.take(self.pack({**ok, n: b'x'}, name='h.zip'), self.game)
        # a backslash: the zip module turns it into / when it reads on Windows, so the original name counts
        p = self.pack({**ok, 'QQQQxx.dds': b'x'}, name='h.zip')
        write(p, read(p).replace(b'QQQQxx.dds', b'..\\..\\.dds'))
        with self.assertRaisesRegex(c.UserError, 'lead outside'):
            dw5_hdpack.take(p, self.game)
        p = os.path.join(self.room, 'l.zip')
        with zipfile.ZipFile(p, 'w') as z:
            i = zipfile.ZipInfo('00000003_64x64.dds')
            i.create_system, i.external_attr = 3, 0o120777 << 16
            z.writestr(i, 'C:/Windows/win.ini')
        with self.assertRaisesRegex(c.UserError, 'link'):
            dw5_hdpack.take(p, self.game)
        with self.assertRaisesRegex(c.UserError, 'twice'):
            dw5_hdpack.take(self.pack({**ok, '00000002_64X64.dds': dds()}, name='d.zip'), self.game)
        with self.assertRaisesRegex(c.UserError, 'twice'):
            dw5_hdpack.take(self.pack({**ok, 'b/00000002_64x64.dds': dds()}, name='d.zip'), self.game)
        p = self.pack(ok, name='e.zip')             # the bit that says "locked with a password"
        d = bytearray(read(p))
        d[6] |= 1
        d[d.index(b'PK\1\2') + 8] |= 1
        write(p, bytes(d))
        with self.assertRaisesRegex(c.UserError, 'password'):
            dw5_hdpack.take(p, self.game)
        p = self.pack({'00000002_512x512.dds': dds(512, 512, os.urandom(64))}, name='c.zip')
        d = bytearray(read(p))
        d[len(d) // 2 - 40] ^= 0xFF
        write(p, bytes(d))
        with self.assertRaisesRegex(c.UserError, 'damaged|another size'):
            dw5_hdpack.take(p, self.game)
        for data, word in ((b'no', 'not a zip'), (b'PK\5\6' + bytes(18), 'no picture')):
            with self.assertRaisesRegex(c.UserError, word):
                dw5_hdpack.take(write(os.path.join(self.room, 'n.zip'), data), self.game)
        with self.assertRaisesRegex(c.UserError, 'another game'):
            dw5_hdpack.take(self.pack({**ok, 'pack.json': '{"game":"dw8"}'}, name='g.zip'), self.game)
        self.assertEqual(tree(self.game), before)
        self.assertFalse(os.path.exists(os.path.join(self.room, 'x.dds')))

    def test_bomb(self):
        p = os.path.join(self.room, 'b.zip')
        with zipfile.ZipFile(p, 'w', zipfile.ZIP_DEFLATED) as z:
            with z.open('00000002_64x64.dds', 'w', force_zip64=True) as h:
                h.write(dds())
                for _ in range(100):
                    h.write(bytes(1 << 20))
        with self.assertRaisesRegex(c.UserError, 'too large'):
            dw5_hdpack.take(p, self.game)

    def test_bad_pictures_are_left_out(self):
        r = dw5_hdpack.inspect(self.pack({'00000002_64x64.dds': dds(), '00000003_64x64.dds': dds(four=b'DXT1'), '00000004_64x64.dds': dds(cut=1),
                                          '00000005_64x64.dds': b'hello', '00000006_5000x64.dds': dds(), 'title.dds': dds(), 'readme.txt': b'hi',
                                          '00000007_64x32.dds': dds(), '00000008_64x64.dds': dds(four=b'DXT3'),
                                          '00000009_64x64.dds': dds(16, 16, four=b'DXT1', levels=5, cut=1)}), self.game)
        self.assertEqual((r['count'], r['bad_count'], r['other']), (3, 6, 1))

    def test_cancel(self):
        before = tree(self.game)
        c._cancel.set()
        with self.assertRaises(c.Cancelled):
            dw5_hdpack.take(self.pack(self.GOOD), self.game)
        c._cancel.clear()
        self.assertEqual(tree(self.game), before)


class Mods(Installed):
    def mod(self, id_, files, info='{"name":"%s"}'):
        for n, d in files.items():
            write(os.path.join(self.home, 'mods', id_, n), d)
        if info is not None:
            write(os.path.join(self.home, 'mods', id_, 'mod.json'), info % id_ if '%s' in info else info)

    def test_order_and_back(self):
        plain = tree(self.game)
        self.mod('A', {'entries/5.bin': b'A5', 'entries/6.bin': b'A6' * 3000, 'hd/00000001_64x64.dds': dds(fill=b'A')})
        self.mod('B', {'entries/5.bin': b'B5', 'entries/2172.bin': b'mode', 'hd/00000001_64x64.dds': dds(fill=b'B')})
        g = self.game
        r = dw5_mods.put(g, ['A', 'B'], ['A', 'B'])
        self.assertEqual([(x['what'], x['mods']) for x in r['conflicts']], [('Data entry 5', ['A', 'B']), ('Picture 00000001_64x64', ['A', 'B'])])
        self.assertTrue(r['changed'])
        self.assertFalse(dw5_mods.apply(g)['changed'])
        self.assertEqual((entry(self.home, 'LINKDATA', 5), entry(self.home, 'LINKDATA', 6), entry(self.home, 'LINKDAT2', 1), entry(self.home, 'LINKDATA', 1)), (b'B5', b'A6' * 3000, b'mode', b'text1'))
        self.assertEqual(self.shown(), {'00000001_64x64.dds': b'B'})
        dw5_mods.put(g, ['B', 'A'], ['A', 'B'])
        dw5_mods.apply(g)
        self.assertEqual(entry(self.home, 'LINKDATA', 5), b'A5')
        self.assertEqual(self.shown(), {'00000001_64x64.dds': b'A'})
        dw5_mods.put(g, ['B', 'A'], [])
        dw5_mods.apply(g)
        after = tree(g)
        for k in plain:
            if not k.startswith('dw5ude'):
                self.assertEqual(after[k], plain[k], k)

    def test_a_shared_data_file_is_left_alone(self):
        big = os.path.join(self.home, 'linkdata', 'LINKDATA.BIN')
        other = os.path.join(self.room, 'other.bin')
        os.link(big, other)
        d = read(other)
        self.mod('A', {'entries/5.bin': b'A5'})
        dw5_mods.put(self.game, ['A'], ['A'])
        with self.assertRaisesRegex(c.UserError, 'shared'):
            dw5_mods.apply(self.game)
        self.assertEqual(read(other), d)
        self.assertEqual(entry(self.home, 'LINKDATA', 5), b'F' * 2000)

    def test_not_from_this_launcher(self):
        shutil.rmtree(os.path.join(self.home, 'base'))
        self.mod('A', {'entries/5.bin': b'A5'})
        dw5_mods.put(self.game, ['A'], ['A'])
        with self.assertRaisesRegex(c.UserError, 'not installed by this launcher'):
            dw5_mods.apply(self.game)

    def test_cut_off_leaves_a_whole_game(self):
        self.mod('A', {'entries/5.bin': b'A5', 'entries/6.bin': b'A6'})
        dw5_mods.put(self.game, ['A'], ['A'])
        c._cancel.set()
        with self.assertRaises(c.Cancelled):
            dw5_mods.apply(self.game)
        c._cancel.clear()
        self.assertEqual(entry(self.home, 'LINKDATA', 5), b'F' * 2000)
        self.assertTrue(dw5_mods.shown(self.game)['changed'])
        dw5_mods.apply(self.game)
        self.assertEqual(entry(self.home, 'LINKDATA', 6), b'A6')

    def test_faulty_mods(self):
        self.mod('no', {'entries/5.bin': b'x'}, None)
        self.mod('broken', {'entries/5.bin': b'x'}, '{')
        self.mod('far', {'entries/999.bin': b'x'})
        self.mod('empty', {'readme.txt': b'x'})
        self.mod('pic', {'hd/00000001_64x64.dds': b'x'})
        self.mod('loose', {'entries/5.bin': b'x', 'data/a.lua': b'x'})
        r = {m['id']: m for m in dw5_mods.put(self.game, [], ['no', 'broken', 'far', 'empty', 'pic', 'loose'])['mods']}
        self.assertEqual([k for k in sorted(r) if r[k]['error']], ['broken', 'empty', 'far', 'no', 'pic'])
        self.assertIn('not used', r['loose']['notes'][0])
        dw5_mods.apply(self.game)
        self.assertEqual(entry(self.home, 'LINKDATA', 5), b'x')

    def test_add_and_delete(self):
        z = os.path.join(self.room, 'My mod!.zip')
        with zipfile.ZipFile(z, 'w') as h:
            h.writestr('top/mod.json', '{"name":"Mine","version":2}')
            h.writestr('top/entries/7.bin', 'seven')
        r = dw5_mods.add(self.game, z)
        self.assertEqual((r['added'], r['mods'][0]['name'], r['mods'][0]['enabled']), ('My mod_', 'Mine', False))
        with self.assertRaisesRegex(c.UserError, 'already'):
            dw5_mods.add(self.game, z)
        dw5_mods.put(self.game, ['My mod_'], ['My mod_'])
        dw5_mods.apply(self.game)
        self.assertEqual(entry(self.home, 'LINKDATA', 7), b'seven')
        self.assertEqual(dw5_mods.delete(self.game, 'My mod_')['mods'], [])
        self.assertEqual(entry(self.home, 'LINKDATA', 7), b'H' * 2000)
        with self.assertRaises(c.UserError):
            dw5_mods.delete(self.game, '..')
        with zipfile.ZipFile(z, 'w') as h:
            h.writestr('mod.json', '{}')
            h.writestr('../../evil.txt', 'x')
        with self.assertRaisesRegex(c.UserError, 'refused'):
            dw5_mods.add(self.game, z)
        self.assertFalse(os.path.exists(os.path.join(self.game, 'evil.txt')))


class Steam(unittest.TestCase):
    """On a made-up Steam folder; the real one is never looked at."""
    def setUp(self):
        self.steam = os.path.join(tempfile.mkdtemp(dir=ROOM), 'Steam \u4e2d')
        self.exe = 'C:\\Games\\DW5 \u4e2d\\DW5Launcher.exe'
        self.vdf = os.path.join(self.steam, 'userdata', '1234', 'config', 'shortcuts.vdf')
        os.makedirs(os.path.dirname(self.vdf))
        os.makedirs(os.path.join(self.steam, 'userdata', '0'))
        os.makedirs(os.path.join(self.steam, 'userdata', 'ac'))
        self.runs = False
        dw5_steam.running, dw5_steam.active = lambda: self.runs, lambda: 0

    def go(self, what, *more):
        return dw5_steam.main([what, '--exe', self.exe, '--steam', self.steam, *more])

    @staticmethod
    def game(i, name, exe=b'"D:\\x\\game.exe"', more=b''):
        return b'\0%d\0\2AppId\0\1\2\3\x84\1appname\0%s\0\1exe\0%s\0%s\7Big\0\x08\x08\x08\x08\x08\x08\x08\x08\0tags\0\0010\0fav \x08 orite\0\x08\x08' % (i, name, exe, more)

    def file(self, *games):
        return b'\0shortcuts\0' + b''.join(games) + b'\x08\x08'

    def test_new_file_and_out_again(self):
        self.assertEqual(self.go('status'), dict(found=True, running=False, account=True, added=False, here=False, strange=False))
        r = self.go('add')
        self.assertTrue(r['changed'] and r['here'] and not r['backup'])
        d = read(self.vdf)
        row, = dw5_steam.games(d)[0]
        self.assertEqual(dw5_steam.text(d, row, b'Exe'), '"%s"' % self.exe)
        self.assertEqual(dw5_steam.text(d, row, b'LaunchOptions'), '--play')
        self.assertTrue(dw5_steam.number(d, row, b'appid') & 0x80000000)
        self.assertFalse(self.go('add')['changed'], 'a second time changes nothing')
        self.assertEqual(read(self.vdf), d)
        self.go('remove')
        self.assertEqual(read(self.vdf), self.file())

    def test_others_stay(self):
        old = self.file(self.game(0, b'One'), self.game(1, 'Zwei \u4e2d'.encode(), more=b'\1odd\0\xff\xfe\0'))
        write(self.vdf, old)
        r = self.go('add')
        self.assertEqual(read(r['backup']), old)
        d = read(self.vdf)
        self.assertTrue(d.startswith(old[:-2]), 'everything before ours is as it was')
        self.assertEqual([x[1] for x in dw5_steam.games(d)[0]], [b'0', b'1', b'2'])
        # a game added behind ours, then ours goes
        write(self.vdf, d[:-2] + self.game(3, b'Later') + b'\x08\x08')
        self.go('remove')
        self.assertEqual(read(self.vdf), self.file(self.game(0, b'One'), self.game(1, 'Zwei \u4e2d'.encode(), more=b'\1odd\0\xff\xfe\0'), self.game(2, b'Later')))
        self.assertFalse(self.go('remove')['changed'])

    def test_moved_and_double(self):
        mine = self.game(0, b'My own name', b'"E:\\old\\DW5Launcher.exe"')
        write(self.vdf, self.file(mine, self.game(1, b'X'), self.game(2, b'again', b'E:\\old\\dw5launcher.exe')))
        u = self.go('status')
        self.assertTrue(u['added'] and not u['here'])
        u = self.go('add')
        d = read(self.vdf)
        rows = dw5_steam.games(d)[0]
        self.assertTrue(u['here'])
        self.assertEqual([dw5_steam.text(d, r, b'AppName') for r in rows], ['My own name', 'X'])
        self.assertEqual(dw5_steam.number(d, rows[0], b'appid'), 0x84030201, 'its number stays, and with it the pictures and hours')
        self.assertEqual(dw5_steam.program(d, rows[0]), self.exe)
        self.assertIn(self.game(1, b'X'), d)

    def test_running_steam(self):
        write(self.vdf, self.file(self.game(0, b'One')))
        self.runs, before = True, tree(self.steam)
        for what in ('add', 'remove'):
            with self.assertRaisesRegex(c.UserError, 'Close Steam'):
                self.go(what)
        self.assertEqual(before, tree(self.steam))
        self.assertTrue(self.go('status')['found'])

    def test_steam_starts_meanwhile(self):
        write(self.vdf, self.file(self.game(0, b'One')))
        answers = [False, True]
        dw5_steam.running = lambda: answers.pop(0)
        with self.assertRaisesRegex(c.UserError, 'Nothing was changed'):
            self.go('add')
        self.assertEqual(read(self.vdf), self.file(self.game(0, b'One')))

    def test_steam_is_closed_first(self):
        write(self.vdf, self.file(self.game(0, b'One')))
        self.runs, asked = True, []

        def shutdown(args):
            asked.append(args)
            self.runs = False
        with unittest.mock.patch.object(dw5_steam.subprocess, 'Popen', shutdown):
            r = self.go('add', '--close')
            self.assertEqual(asked, [[os.path.join(self.steam, 'steam.exe'), '-shutdown']])
            self.assertTrue(r['closed'] and r['here'] and r['program'] == asked[0][0])
            self.assertFalse(self.go('remove', '--close')['closed'], 'Steam that does not run is not touched')
        self.assertEqual(len(asked), 1)

    def test_steam_that_does_not_close(self):
        write(self.vdf, self.file(self.game(0, b'One')))
        self.runs, before, clock = True, tree(self.steam), iter(range(0, 1000, 20))
        with unittest.mock.patch.object(dw5_steam.subprocess, 'Popen'), unittest.mock.patch.object(dw5_steam.time, 'sleep'), \
                unittest.mock.patch.object(dw5_steam.time, 'monotonic', lambda: next(clock)), self.assertRaisesRegex(c.UserError, 'did not close'):
            self.go('add', '--close')
        self.assertEqual(before, tree(self.steam))

    def test_only_the_account_that_is_signed_in(self):
        os.makedirs(os.path.join(self.steam, 'userdata', '99', 'config'))
        with self.assertRaisesRegex(c.UserError, 'Sign in once'):       # two, and nothing says which
            self.go('add')
        self.assertFalse(self.go('status')['account'])
        write(os.path.join(self.steam, 'config', 'loginusers.vdf'), '"users"\n{\n\t"%d"\n\t{\n\t\t"AccountName"\t\t"secret"\n\t\t"PersonaName"\t\t"A \\"B\\" \u4e2d"\n\t\t"MostRecent"\t\t"1"\n\t}\n}\n' % (dw5_steam.FIRST_ID + 1234))
        r = self.go('add')
        self.assertTrue(r['here'] and os.path.exists(self.vdf))
        self.assertEqual(os.listdir(os.path.join(self.steam, 'userdata', '99', 'config')), [])
        for word in ('secret', 'B', '1234', '99'):
            self.assertNotIn(word, json.dumps({k: v for k, v in dict(r, **self.go('status')).items() if k not in ('program', 'backup')}))
        dw5_steam.active = lambda: 99                                   # signed in now goes before signed in last
        self.assertFalse(self.go('status')['here'])
        self.go('add')
        self.assertTrue(os.path.exists(os.path.join(self.steam, 'userdata', '99', 'config', 'shortcuts.vdf')))

    def test_strange_files_are_left_alone(self):
        good = self.file(self.game(0, b'One'), self.game(1, b'Two'))
        for bad in [good[:n] for n in range(1, len(good))] + [b'x', good + b'x', b'\0other\0\x08\x08', b'"shortcuts"\n{\n}\n', good.replace(b'\7Big', b'\x55Big'),
                                                             b'\0shortcuts\0' + b'\0a\0' * 5000]:
            write(self.vdf, bad)
            with self.assertRaisesRegex(c.UserError, 'left as it is'):
                self.go('add')
            self.assertEqual(read(self.vdf), bad)
        self.assertEqual(os.listdir(os.path.dirname(self.vdf)), ['shortcuts.vdf'])


class StandardInput(unittest.TestCase):
    def test_a_question_about_it_is_answered(self):
        """Loading a library asks Windows what the standard input is. That must not wait until the launcher closes it."""
        code = ("import sys, ctypes; sys.path.insert(0, %r); import dw5_common as c, msvcrt, time\n"
                "def main(a):\n    time.sleep(.3)\n    return dict(kind=ctypes.windll.kernel32.GetFileType(ctypes.c_void_p(msvcrt.get_osfhandle(0))))\nc.run_tool(main)" % TOOLS)
        p = subprocess.Popen([sys.executable, '-X', 'utf8', '-B', '-c', code, '--ipc'], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        try:
            self.assertEqual(p.wait(10), 0)
            self.assertEqual(json.loads(p.stdout.read())['kind'], 3)
        finally:
            p.kill()
            p.stdin.close(), p.stdout.close()


if __name__ == '__main__':
    r = unittest.main(exit=False, verbosity=1).result
    shutil.rmtree(ROOM, ignore_errors=True)
    sys.exit(not r.wasSuccessful())
