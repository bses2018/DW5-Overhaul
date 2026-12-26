"""What is inside the disc files that Destiny Mode needs."""
from ui_pack import *
import struct
PIECES={66:3,67:2,69:2,70:52}
def raw(e):
    d=xl(e); return unlz(d) if d[:4]==b'LZP2' else d
def secs(d):
    n=struct.unpack_from('<I',d)[0]; s=struct.unpack_from('<%dI'%n,d,4); p=(4+4*n+15)//16*16; o=[]
    for z in s: o.append(d[p:p+16*z]); p+=16*z
    return o,d[p:]
def desc(s):
    if s[:4]==b'TIM2':
        n=struct.unpack_from('<H',s,6)[0]; tot,cs,ims,hs,nc,pf,mm,ct,it,w,h=struct.unpack_from('<IIIHHBBBBHH',s,16); return '%dx%d%s%s%s'%(w,h,'/%d'%it,'' if n==1 else ' n%d'%n,'' if mm<2 else ' mip%d'%mm)
    return repr(s[:8])
if __name__=='__main__':
    for e in(36,38,65,66,67,68,69,71,72):
        d=raw(e); k=PIECES.get(e,1); z=len(d)//k
        for i in range(k):
            s,rest=secs(d[i*z:(i+1)*z]); print(e,i,len(s),' | '.join(desc(x) for x in s),'rest nonzero' if any(rest) else '')
    d=raw(70); print(70,{desc(d[i*0x17800:]) for i in range(52)},len(d)/0x17800)
