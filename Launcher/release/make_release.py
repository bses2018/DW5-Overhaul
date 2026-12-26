"""Puts a release folder together: make_release.py OUT_FOLDER      (an earlier one of the same name is replaced)
Takes what is built now: Launcher\\build\\Release, Overhaul\\build\\x86\\Release\\dinput8.dll, Empires\\, work\\release\\python. Run sync_pipeline.py first.
Better: build_beta.py, which checks before and scans after"""
import hashlib, os, re, shutil, sys
H = os.path.dirname(os.path.abspath(__file__))
L, R = os.path.dirname(H), os.path.dirname(os.path.dirname(H))
VERSION = 'beta 1'
out = os.path.abspath(sys.argv[1])
if os.path.exists(out) and not os.path.exists(out + r'\VERSION.txt'):
    sys.exit('this folder is not a release')
shutil.rmtree(out, ignore_errors=True)
os.makedirs(out + r'\licences'), os.makedirs(out + r'\payload'), os.makedirs(out + r'\tools')
put = lambda src, dst: shutil.copyfile(src, os.path.join(out, dst))
skip = shutil.ignore_patterns('__pycache__', '*.pyc', '*.pdb', '*.log', '*.bak', 'tables.json')
put(L + r'\build\Release\DW5Launcher.exe', 'DW5Launcher.exe')
for f in 'dw5_common dw5_hdmake dw5_hdpack dw5_install dw5_mods dw5_package dw5_saves dw5_steam hdlayers'.split():
    put('%s\\tools\\%s.py' % (L, f), 'tools\\%s.py' % f)
shutil.copytree(L + r'\pipeline', out + r'\pipeline', ignore=skip)
put(R + r'\Overhaul\build\x86\Release\dinput8.dll', r'payload\dinput8.dll')
put(R + r'\EnglishPatch\build\dw5script.dat', r'payload\dw5script.dat')
shutil.copytree(R + r'\Empires', out + r'\empires', ignore=shutil.ignore_patterns('__pycache__', 'tests', '*.bak', '*.log', '*.pdb', '*.orig'))
shutil.copytree(R + r'\work\release\python', out + r'\python', ignore=skip)
# The upscaler, as its maker gives it out: only the files that are used, each checked.
UP, SUMS = R + r'\work\release\dl\realesrgan_x', {
    'realesrgan-ncnn-vulkan.exe': '07e49f7cbb4ede01ae4dd4c399d3a7e5846e3d2085c3128eff881e55cb7b1a0c',
    'vcomp140.dll': '8f72ef2e483465444b2059fc6744d6cb22cd8d8a27f6fa56befd2a42dcd0f78b',
    'models\\realesrgan-x4plus.bin': '713ee713b0353afaa27976f0563a64a5043bd70b9bd8936c2e26e25ebcdbcddf',
    'models\\realesrgan-x4plus.param': '35330ececcea33b6c397a72548e788d5d53becee4734c50b7fada36e89f10a86',
    'models\\realesr-animevideov3-x4.bin': '548a36f9c3f4ab8da56cd3b13badf23968bee207b396dad14d04b830e5f2ab2d',
    'models\\realesr-animevideov3-x4.param': '850a248e7c14c27e5bd8cf7265113a9441036a7db63963bb8aa5169d788a435e'}
os.makedirs(out + r'\upscaler\models')
for f, sum_ in SUMS.items():
    if hashlib.sha256(open(os.path.join(UP, f), 'rb').read()).hexdigest() != sum_:
        sys.exit('the upscaler is not the known one: ' + f)
    put(os.path.join(UP, f), os.path.join('upscaler', f))
shutil.copytree(H + r'\upscaler', out + r'\licences\upscaler')
# SafeDiscShim, unchanged from its author's page, with its source and licence (GPL 3.0). The launcher starts the installer only when the player agrees.
SHIM = R + r'\work\release\dl\shim'
os.makedirs(out + r'\safediscshim')
for f, sum_ in (('SafeDiscShim_Setup_0.9.0.exe', 'b4c355ec63047a09c20c286c083fcad1031d47a2c17eac0de12b96d377ec369f'),
                ('SafeDiscShim-0.9.0-source.zip', '6c48e7104ff496eae84bc052a583d461f1a0e92ecef83a89c8e0b7af68bb1c51')):
    if hashlib.sha256(open(os.path.join(SHIM, f), 'rb').read()).hexdigest() != sum_:
        sys.exit('SafeDiscShim is not the known one: ' + f)
    put(os.path.join(SHIM, f), os.path.join('safediscshim', f))
put(R + r'\SafeDiscShim-0.9.0\LICENSE.md', r'safediscshim\LICENSE.md')
put(H + r'\README.txt', 'README.txt')
notices = open(H + r'\NOTICES.txt', encoding='ascii').read()
put(H + r'\NOTICES.txt', r'licences\NOTICES.txt')
cache = open(R + r'\Overhaul\build\x86\CMakeCache.txt').read()
place = lambda k: re.search('FETCHCONTENT_SOURCE_DIR_%s:PATH=(.+)' % k, cache)
deps = R + r'\Overhaul\build\x86\_deps'
put((place('SDL3')[1] if place('SDL3') else deps + r'\sdl3-src') + r'\LICENSE.txt', r'licences\SDL3.txt')
put((place('MINHOOK')[1] if place('MINHOOK') else deps + r'\minhook-src') + r'\LICENSE.txt', r'licences\minhook.txt')
put(deps + r'\imgui-src\LICENSE.txt', r'licences\imgui.txt')
put(R + r'\Overhaul\src\gfx\shaders\smaa\LICENSE.txt', r'licences\SMAA.txt')
put(os.path.join(H, 'DW6-Overhaul.txt'), r'licences\DW6-Overhaul.txt')
if os.path.exists(H + r'\LICENCE.txt'):
    put(H + r'\LICENCE.txt', 'LICENCE.txt')
elif 'NOT DECIDED YET' not in notices:
    sys.exit('LICENCE.txt is missing')
files = sorted(os.path.relpath(os.path.join(b, f), out) for b, _, fs in os.walk(out) for f in fs)
with open(out + r'\VERSION.txt', 'w', newline='\n') as h:
    h.write('Dynasty Warriors 5 Ultimate Definitive Edition Overhaul, %s\n\nSHA-256 of our own files:\n' % VERSION)
    for f in files:
        if not f.startswith('python\\'):
            h.write('%s  %s\n' % (hashlib.sha256(open(os.path.join(out, f), 'rb').read()).hexdigest(), f))
print(len(files) + 1, 'files, %.0f MB' % (sum(os.path.getsize(os.path.join(out, f)) for f in files) / 1e6), '' if os.path.exists(out + r'\LICENCE.txt') else '; NO LICENCE CHOSEN YET')
