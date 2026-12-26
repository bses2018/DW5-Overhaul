"""Stands in for realesrgan-ncnn-vulkan.exe: the same command line, enlarged by the processor. MODE (environment) says what goes wrong:
  memory:N   with tiles over N (or 0) it says so and leaves black pictures      half   the second picture is cut off, then it ends with an error
  slow       half a second for each picture      never:TEXT   nothing but an error"""
import os
import sys
import time
from PIL import Image

a = dict(zip(sys.argv[1::2], sys.argv[2::2]))
mode, _, value = os.environ.get('MODE', '').partition(':')
tile = int(a.get('-t', 0))
with open(os.environ['CALLS'], 'a') as h:
    h.write('%s %s %s %d\n' % (a['-n'], a['-t'], a['-j'], len(os.listdir(a['-i']))))
sys.stderr.write('[0 Stand-in]  queueC=0[1]\n0.00%\n')
if mode == 'never':
    sys.stderr.write(value + '\n')
    sys.exit(255)
black = mode == 'memory' and (not tile or tile > int(value))
if black:
    sys.stderr.write('vkQueueSubmit failed -4\n')
    sys.stderr.flush()
for i, n in enumerate(sorted(os.listdir(a['-i']))):
    im = Image.open(os.path.join(a['-i'], n)).convert('RGB')
    im = im.resize((im.width * 4, im.height * 4), Image.BICUBIC)
    if black:
        im.paste((0, 0, 0), (0, 0, *im.size))
    p = os.path.join(a['-o'], n)
    im.save(p)
    if mode == 'half' and i == 1:
        with open(p, 'r+b') as h:
            h.truncate(os.path.getsize(p) // 2)
        sys.exit(1)
    if mode == 'slow':
        time.sleep(.5)
