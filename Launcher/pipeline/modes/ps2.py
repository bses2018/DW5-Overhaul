import struct,re
import os
ISO={'dw5':(os.environ['DW5_US_ISO'],dict(DATA=(1642,25632,2113),VOI=(1659,120032,253030),SE=(1655,4944,247746),BGM=(1658,736,472370))),
'xl':(os.environ['DW5_XL_ISO'],dict(DATA=(1805,36752,2513),VOI=(1828,207936,373203),SE=(1824,6448,366114),BGM=(1823,1200,755597)))}
def idx(g,k):
    p,t=ISO[g]; l,s,b=t[k]; f=open(p,'rb'); f.seek(l*2048); d=f.read(s)
    n=struct.unpack_from('<I',d,4)[0]
    return d[:16],[struct.unpack_from('<IIII',d,16+16*i) for i in range((s-16)//16)],b,f
if __name__=='__main__':
  A=re.compile(rb"[A-Z][A-Za-z ,.'!?\-]{11,}")
  for g in ISO:
    for k in ('DATA','VOI','SE','BGM'):
        h,e,b,f=idx(g,k); print(g,k,h.hex(' '),len(e),e[:3])
    h,e,b,f=idx(g,'DATA'); out=[]
    for i,(s,c,sz,z) in enumerate(e):
        if sz>1500000: out.append((i,sz,'big',0)); continue
        f.seek((b+s)*2048); d=f.read(sz)
        out.append((i,sz,d[:12].hex(),sum(len(x) for x in A.findall(d) if b' ' in x)))
    open(g+'_entries.tsv','w').write('\n'.join('\t'.join(map(str,r)) for r in out))
    for r in sorted(out,key=lambda r:-r[3])[:40]: print(r)
