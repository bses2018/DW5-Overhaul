"""test_tools.py in groups at the same time, each with a room of its own.   python tests\\parallel.py [GROUPS]   Ends with 1 when anything failed."""
import os, re, subprocess, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
T = os.path.join(HERE, 'test_tools.py')
n = int(sys.argv[1]) if len(sys.argv) > 1 else 10
tests, cls = [], ''
for line in open(T, encoding='utf-8'):
    m = re.match(r'class (\w+)', line)
    if m:
        cls = m[1]
    m = re.match(r'    def (test\w*)', line)
    if m:
        tests.append('%s.%s' % (cls, m[1]))
t0 = time.time()
ps = [(g, subprocess.Popen([sys.executable, '-B', T, *g], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, creationflags=0x4000))
      for g in (tests[i::n] for i in range(n)) if g]
bad = ran = 0
for g, p in ps:
    out = p.communicate()[0]
    m = re.search(r'^Ran (\d+) test', out, re.M)
    ran += int(m[1]) if m else 0
    if p.returncode or not m or int(m[1]) != len(g):
        bad += 1
        print('GROUP FAILED', p.returncode, g, '\n', out[-3000:])
print('%d of %d tests ran, %d groups failed, %.0f s' % (ran, len(tests), bad, time.time() - t0))
sys.exit(bool(bad or ran != len(tests)))
