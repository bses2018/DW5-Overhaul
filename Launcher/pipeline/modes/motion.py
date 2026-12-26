"""One animation out of the PC's own motion files, found the way the game does (5099e0)."""
import struct
from lib import pc
from dx import mem
def row(i): return mem(0x697e48+12*i,12)
def bank(d,o):
    if not o: return []
    assert d[o:o+4]==b'BPK0',d[o:o+4]; n=struct.unpack_from('<I',d,o+4)[0]; of=struct.unpack_from('<%dI'%n,d,o+12); srt=sorted(x for x in of if x)
    end=lambda x:next((y for y in srt if y>x),None)
    return [(o+x,(o+end(x)) if end(x) else None) if x else None for x in of]
class Motion:
    def __init__(s,i):
        s.id=i; r=row(i); s.entry=struct.unpack_from('<h',r,8)[0]; d=s.d=pc(s.entry); h=struct.unpack_from('<8I',d); assert d[:4]==b'BPK0'
        s.table=d[h[3]:h[3]+0x1000]; lim=sorted([x for x in h[3:8] if x]+[len(d)]); s.banks=[]
        for x in h[5:8]:
            e=next((y for y in lim if y>x),len(d)) if x else 0
            s.banks.append([(a,(b or e)) if q else None for q in bank(d,x) for a,b in [q or (0,0)]])
        s.other=[None if r[4+k]==0xff else Motion(r[4+k]).banks_src(k) for k in(0,1)]
    def banks_src(s,k): return s.d,s.banks[k]
    def get(s,slot):
        f=s.table[16*slot:16*slot+16]; m=struct.unpack_from('<I',f,4)[0]; b0=s.other[0] or (s.d,s.banks[0]); b1=s.other[1] or (s.d,s.banks[1])
        if f[15]&2: return None         # shared bank of the game, not in this file
        src=(s.d,s.banks[2]) if f[15]&1 and s.banks[2] else None
        if src is None and not f[15]&1 and m>=0x81 and b1[1]: src=(b1[0],b1[1]); m-=0x81
        elif src is None: src=b0; m=0 if f[15]&5 or not f[0]&1 and m>=0x81 else m
        d,b=src; q=b[m] if m<len(b) else None
        if q is None: q=b[0]
        return d[q[0]:q[1]]
if __name__=='__main__':
    sp=struct.unpack('<53h',mem(0x694290,106)); 
    for i in range(0x35):
        try:
            M=Motion(i); a,b=M.get(0),M.get(sp[i]); print(i,M.entry,'idle',len(a),a[:12],'| slot',sp[i],M.table[16*sp[i]:16*sp[i]+16].hex(' ',4),len(b) if b else b,b[:12] if b else '')
        except Exception as e: print(i,repr(e))
