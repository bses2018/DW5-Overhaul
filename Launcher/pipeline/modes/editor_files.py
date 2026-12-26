"""The officer editor's files: 0x880 screen pictures, 0x88E hair, 0x88F fighting styles (editor), 0x891 (Destiny officer)."""
import os,struct
from ui_pack import *
from motion import Motion
from dx import mem
P='modes_out/parts/%d.bin'; OUT='modes_out/files'
def part(i): return open(P%i,'rb').read()
def hair():
    """All parts of a created officer as the editor reads them (48BDC0). For men, then women: 10 hairs (model, second model, texture),
    then model + texture of 10 of kind 0, 10 of kind 1 and 6 of kind 3; at the end three models of kind 3 for the hairs of table 6942FC."""
    bl=[]; EX=mem(0x6942fc,6)
    for sex in(0,1):
        f=2199+102*sex
        for h in range(10): bl+=[part(f+20+3*h+k) for k in range(3)]          # men have no hair 9; the second model of their hair 4 is that of hair 0 (the game sees to it)
        for first,n in((0x8D5,10),(0x8E9,10),(0x8C9,6)):
            for i in range(2*n): bl.append(part(first+102*sex+i)); assert bl[-1],(sex,first,i)
    # The disc fits these three to the hair as it loads them; here they are the plain models.
    bl+=[part(0x8C9+2*EX[2*k]) for k in range(3)]
    n=len(bl); d=struct.pack('<%dI'%(n+1),n,*map(len,bl)); d=d.ljust((n+4)//4*16,b'\0'); return d+b''.join(bl)
SPECIAL=struct.unpack('<53h',mem(0x694290,106))
def styles(ids):
    bl=[]
    for i in ids:
        M=Motion(i); pad=lambda x:(b'\0'*4+x).ljust((len(x)+7)//4*4,b'\0'); bl+=[M.table,pad(M.get(0)),pad(M.get(SPECIAL[i]))]
    n=len(bl); d=struct.pack('<%dI'%(n+1),n,*map(len,bl)); d=d.ljust((n+4)//4*16,b'\0'); return d+b''.join(bl)
if __name__=='__main__':
    os.makedirs(OUT,exist_ok=True)
    W={0x880:lz_store(container([picture(t,SCALE[0x880].get(i,1)) for i,t in enumerate(sections(xl(74)))])),0x88E:hair(),0x88F:styles(range(0x32)),0x891:styles(range(0x32,0x35))}
    for k,v in W.items(): open('%s/%d.bin'%(OUT,k),'wb').write(v); print(hex(k),k,len(v))
    # read them back the way the game does
    for e,ids in((0x88F,0x32),(0x891,3)):
        d=W[e]; c=struct.unpack_from('<I',d)[0]; p=((c+4)//4)*16
        for k in range(c):
            z=struct.unpack_from('<I',d,4+4*k)[0]; assert (z==0x1000) if k%3==0 else d[p+4:p+12]==b'_A1G0400'; p+=z
        assert p==len(d) and c==3*ids
