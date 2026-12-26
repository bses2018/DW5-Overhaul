import struct,ps2
from lib import pc
H,E,B,F=ps2.idx('xl','DATA')
def xl(i):
    s,c,sz,z=E[i]; F.seek((B+s)*2048); return F.read(sz)
if __name__=='__main__':
    print('officers on the disc');
    for i in (768,769,770,771,773,775,1330,1331): b=xl(i); print(i,len(b),b[:48].hex(' ',4))
    print('parts, male')
    for i in range(1487,1589):
        b=xl(i); print(i,i+712,i-1487,len(b),b[:32].hex(' ',4))
    print('female sizes',[len(xl(i)) for i in range(1589,1691)][:102])
    print('PC motion 541/542',[ (len(pc(i)),pc(i)[:8]) for i in (541,542)])
