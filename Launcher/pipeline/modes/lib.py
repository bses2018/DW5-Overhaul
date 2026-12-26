import sys,struct,re
import idx as I, ps2
_e,_,_=I.idx(I.G+'linkdata/LINKDATA.IDX'); _f=open(I.G+'linkdata/LINKDATA.BIN','rb')
def pc(i): s,c,sz,z=_e[i]; _f.seek(s*2048); return _f.read(sz)
_c={}
def p2(g,i):
    if g not in _c: _c[g]=ps2.idx(g,'DATA')
    h,e,b,f=_c[g]; s,c,sz,z=e[i]; f.seek((b+s)*2048); return f.read(sz)
def secs(b):
    n=struct.unpack_from('<I',b)[0]; 
    return n,struct.unpack_from('<%dI'%min(n*2,24),b,4)
