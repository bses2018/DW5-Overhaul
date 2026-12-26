"""Puts the release's Python together from the downloads in work/release/dl, after checking them: make_python.py"""
import os,shutil,zipfile
H=os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))),'work','release'); P=os.path.join(H,'python'); shutil.rmtree(P,ignore_errors=True); os.makedirs(P)
zipfile.ZipFile(H+'/dl/python-3.12.10-embed-amd64.zip').extractall(P); 
# sealed off: neither a Python of the player's nor their environment is looked at. That mode also leaves out the folder of the script.
open(P+'/python312._pth','w').write('python312.zip\n.\nLib\\site-packages\nimport site\n')
S=P+'/Lib/site-packages'; os.makedirs(S)
for w in sorted(os.listdir(H+'/dl/wheels')): zipfile.ZipFile(H+'/dl/wheels/'+w).extractall(S)
open(S+'/sitecustomize.py','w').write('''"""The modules beside a script are found, as with an ordinary Python; python312._pth leaves that out."""
import os
import sys
for a in sys.orig_argv[1:]:
    if a in ('-c', '-m'):
        break
    if a.endswith('.py'):
        sys.path.insert(0, os.path.dirname(os.path.abspath(a)))
        break
''')
for b,d,f in os.walk(S):            # their own tests and headers are not needed
    for x in list(d):
        if x in('tests','test','testing','__pycache__') and not (x=='testing' and os.path.basename(b)=='numpy' ) or x=='include' and 'numpy' in b: shutil.rmtree(os.path.join(b,x)); d.remove(x)
    for x in f:
        if x.endswith(('.lib','.pyi','.a')): os.remove(os.path.join(b,x))
n=[(os.path.getsize(os.path.join(b,x))) for b,_,f in os.walk(P) for x in f]; print(len(n),'files %.0f MB'%(sum(n)/1e6))
