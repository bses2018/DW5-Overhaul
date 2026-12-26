"""All files of Edit Mode and Destiny Mode as LINKDAT2.BIN/.IDX. The game reads entry 2171 and up from there (the shipped pair is empty).
   mode_files.py build <group>...   groups: video71 video65 pictures styles rest ;  mode_files.py pack <folder>"""
import sys,os,struct
from ui_pack import *
from destiny_list import raw,secs,PIECES
F='modes_out/files/%d.bin'; FIRST,LAST=2171,2492
STYLE,SCRIPT,BATTLE=2403,2456,2478                      # numbers of our own: the game's (0x890+, 0x896+, 0x85A+56) belong to other files here
def put(i,d): open(F%i,'wb').write(d); print(i,hex(i),len(d))
def pics(ss,pc_): return container([picture(t,SCALE.get(pc_,{}).get(i,1)) for i,t in enumerate(ss)])
def pieces(e,k,pc_):
    d=raw(e); z=len(d)//k; o=[]
    for i in range(k):
        p=d[i*z:(i+1)*z]
        if e==70: o.append(picture(p)); continue
        s,_=secs(p); o.append(pics(s,pc_))
    n=max(map(len,o)); n=(n+2047)//2048*2048; return b''.join(x.ljust(n,b'\0') for x in o)
def video71():
    from video import convert
    s,_=secs(raw(71)); assert s[1][:4]==b'MESC'; put(0x887,container([convert(s[0],(512,512)),s[1]]))
def video65():
    from video import convert
    s,_=secs(raw(65)); put(0x881,lz_store(container([convert(s[0],(512,256)),convert(s[1],(512,512))]+[picture(t,SCALE[0x881].get(i,1)) for i,t in enumerate(s) if i>1])))
def pictures():
    for pc_,e in((0x87D,36),(0x87E,38)): put(pc_,pics(secs(raw(e))[0],pc_))
    for pc_,e in((0x884,68),(0x888,72)): put(pc_,(lz_store if xl(e)[:4]==b'LZP2' else bytes)(pics(secs(raw(e))[0],pc_)))
    for pc_,e in((0x882,66),(0x883,67),(0x885,69),(0x886,70)): put(pc_,pieces(e,PIECES[e],pc_))
def styles():
    from editor_files import styles as S
    for i in range(53): put(STYLE+i,S([i]))
def rest():
    for pc_,e in((0x893,333),(0x894,334),(0x895,332)): put(pc_,xl(e))
    for i in range(22): put(SCRIPT+i,xl(350+i))
    for i in range(15): put(BATTLE+i,xl(335+i))
def have(i):
    for p in('modes_out/parts/%d.bin'%i,F%i):
        if os.path.exists(p): return open(p,'rb').read()
UNUSED={2171,2172,2175,*range(0x88A,0x88E),0x890,0x892,0x896}
def pack(out):
    rows=[]; pos=0; empty=[]
    with open(out+'/LINKDAT2.BIN','wb') as f:
        for i in range(FIRST,LAST+1):
            d=have(i)
            if not d:
                assert i in UNUSED or 2199<=i<=2402,('missing',i); empty.append(i); d=b'\0'*16      # one empty sector: a read of nothing never ends in this game
            n=(len(d)+2047)//2048; f.write(d.ljust(n*2048,b'\0')); rows.append((pos,n,len(d),0)); pos+=n
    b=b'SM4L'+struct.pack('<3I',len(rows),pos,0)+b''.join(struct.pack('<4I',*r) for r in rows); open(out+'/LINKDAT2.IDX','wb').write(b)
    print(len(rows),'entries',pos*2048,'bytes; empty:',empty)
    with open(out+'/LINKDAT2.BIN','rb') as f:           # read back
        for i,(s,n,z,_) in enumerate(rows): f.seek(s*2048); d=f.read(z); assert d==(have(FIRST+i) or b'\0'*16)
if __name__=='__main__':
    os.makedirs('modes_out/files',exist_ok=True)
    if sys.argv[1]=='pack': os.makedirs(sys.argv[2],exist_ok=True); pack(sys.argv[2])
    else:
        for g in sys.argv[2:]: globals()[g]()
