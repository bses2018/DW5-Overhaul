"""Pictures of every page, on a made-up installation in a folder of its own: no window, no game, nothing of the player's.
  python tests\\make_shots.py OUT_FOLDER [WxH[@scale] ...]"""
import json
import os
import shutil
import subprocess
import sys

out = os.path.abspath(sys.argv.pop(1))
sizes = sys.argv[1:] or ['1280x720', '1920x1080', '2560x1440', '1920x1080@1.5', '2560x1440@1.5', '1280x1800']
sys.argv[1:] = []
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import test_tools as t      # noqa: E402  (the small game, discs and build tools of the tests)

EXE = os.environ.get('DW5_LAUNCHER') or os.path.join(os.path.dirname(t.TOOLS), 'build', 'Release', 'DW5Launcher.exe')
case = t.Mods()
case.setUp()
try:
    g, h_ = case.game, case.home
    case.mod('Blue flags', {'entries/5.bin': b'A5', 'entries/6.bin': b'A6'}, '{"name":"Blue flags for Wei","version":"1.1","author":"Somebody","description":"The banners of Wei in a darker blue."}')
    case.mod('Portraits', {'hd/00000001_64x64.dds': t.dds(fill=b'A')}, '{"name":"Repainted portraits","version":"0.4","author":"Another player"}')
    case.mod('Night', {'entries/5.bin': b'B5', 'entries/7.bin': b'x' * 9000}, '{"name":"Hu Lao Gate at night","author":"Somebody else","description":"Sky, light and haze of the stage for a battle after dark."}')
    case.mod('Old mod', {'readme.txt': b'x'}, None)
    t.dw5_mods.put(g, ['Blue flags', 'Portraits', 'Night'], ['Blue flags', 'Night'])
    pack = os.path.join(case.room, 'pack')
    t.write(os.path.join(pack, '00000001_64x64.dds'), t.dds(fill=b'p'))
    t.write(os.path.join(pack, '0000000a_64x64.dds'), t.dds(fill=b'p'))
    t.write(os.path.join(pack, 'pack.json'), '{"name":"Upscaled pictures","version":"1.0","description":"Menu words, portraits and icons at four times the size."}')
    t.write(os.path.join(pack, 'hd_empires', '0000000b_64x64.dds'), t.dds(fill=b'e'))
    t.dw5_hdpack.take(pack, g)
    t.write(os.path.join(h_, 'dw5overhaul.ini'), '[Display]\r\nresolution=native\r\nframe_rate=144\r\n[Antialiasing]\r\nmsaa=4x\r\nanisotropic=16x\r\n[HDR]\r\nenabled=1\r\n[Camera]\r\nright_stick=1\r\n')
    t.write(os.path.join(h_, 'dw5overhaul.log'), ''.join('%02d:%02d.%03d  %s\r\n' % (i // 60, i % 60, i * 37 % 1000, s) for i, s in enumerate(
        ['menu: the English text is on', 'device: 3840 x 2160, 32 bit, windowed', 'settings: [Antialiasing] msaa=2', 'hd: 1709 pictures in the folder', 'pad: DualSense Wireless Controller'] * 6)))
    save = os.path.join(case.room, 'Savedata', 'save.dat')
    t.write(save, bytes(0xB3B0))
    import dw5_saves
    for why in ('manual', 'import', 'restore'):
        dw5_saves.keep(save, bytes(0xB3B0), why)
    data = os.path.join(case.room, 'launcher')
    t.write(os.path.join(data, 'steam.json'), json.dumps(dict(found=True, running=True, account=True, added=False, here=False, strange=False)))
    port = os.path.join(case.room, 'DW5E-Recomp')
    t.write(os.path.join(port, 'DW5E.exe'), 'x')
    t.write(os.path.join(port, 'dw5e-data', 'build', 'dw5e.exe'), 'x')
    os.makedirs(data, exist_ok=True)
    with open(os.path.join(data, 'launcher.ini'), 'w', encoding='utf-16') as h:
        h.write('[launcher]\ngame=%s\nus=%s\nxl=%s\nsave=%s\nport=%s\n' % (case.game, case.us, case.xl, save, port))
    with open(os.path.join(data, 'saves_preview.json'), 'w') as h:
        json.dump({'changes': [[1, 'Zhao Yun brought over (4312 KOs)'], [1, 'Xiahou Dun brought over (2980 KOs)'], [1, 'Sun Shang Xiang: weapons added'], [23, 'stage record'],
                               [12, 'Musou Mode record'], [1, 'created officer Li Wen added'], [2, 'item'], [9, 'film'], [1, 'Challenge Mode ranking'], [3, 'Musou Mode game under way']],
                   'notes': ['The PC save has a Destiny Mode game of its own, which stays'], 'expect': 'x'}, h)
    with open(os.path.join(data, 'hd_look.json'), 'w') as h:
        json.dump({'info': {'name': 'DW5 HD pack', 'version': '1.2', 'author': 'A player', 'description': 'All menu pictures and 200 portraits, four times as large.'}, 'count': 14890, 'empires': 4900, 'bytes': 1.42e10,
                   'bad': ['title.dds: the name is not <8 hex digits>_<width>x<height>.dds', '00000004_64x64.dds: it is cut off'], 'bad_count': 2, 'other': 1, 'zip': True, 'replaces': 312,
                   'free': 1.1e12, 'linked': False}, h)
    made = lambda i, name, count, left, size, minutes: {'id': i, 'name': name, 'count': count, 'left': left, 'bytes': size, 'bytes_left': size * left / count, 'failed': 0,
                                                        'seconds': {'low': minutes * 90, 'normal': minutes * 60, 'high': minutes * 50}}
    state = {'ready': True, 'counted': True, 'upscaler': True, 'made': 1662, 'bytes': 3.3e9, 'shown': True, 'waiting': False, 'active': False, 'level': 'normal', 'empires': True, 'free': 2.1e11,
             'changed': False, 'card': 'GeForce GTX 1660', 'work': 5e9, 'chosen': None,
             'categories': [made('menus', 'Menus and words', 1662, 0, 3.3e9, 0), made('portraits', 'Portraits and cards', 1475, 1475, 1.4e9, 74), made('destiny', 'Destiny and Edit Mode', 1469, 700, 1.14e9, 25),
                            made('characters', 'Characters', 1069, 1069, 4.16e9, 41), made('stages', 'Stages', 2642, 2642, 2.76e9, 55), made('films', 'Moving backgrounds', 1663, 1663, 1.69e9, 130),
                            made('empires', 'Empires', 4923, 4923, 4.91e9, 210)]}
    for name, value in (('hd_make', state), ('hd_first', dict(ready=False, counted=False, upscaler=True, made=0, shown=True)),
                        ('hd_making', {'done': 41000, 'total': 100000, 'text': 'Characters', 'left': 6300, 'pictures': 5120, 'of': 9980, 'inside': 412, 'inside_of': 1069, 'state': 'working', 'tile': 0})):
        with open(os.path.join(data, name + '.json'), 'w') as h:
            json.dump(value, h)
    runs = []
    for s in sizes:
        wh, _, k = s.partition('@')
        folder = os.path.join(out, s.replace('@', '_at_'))
        os.makedirs(folder, exist_ok=True)
        runs.append((s, subprocess.Popen([EXE, '--shot', folder, '--size', wh, '--scale', k or '1', '--data', data])))
    for s, p in runs:
        print(s, 'exit code', p.wait(timeout=240))
finally:
    shutil.rmtree(t.ROOM, ignore_errors=True)
