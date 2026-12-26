"""Voices of the player's own officers. The PC release has one stand-in clip in the sound banks of their six voices (0x33-0x38, in the
mode screens, and 0x79-0x7E, in battle), quiet and the same for all. This makes the real ones from the player's Xtreme Legends disc,
whose banks have the same numbers. There are no Japanese ones on that disc, so both languages get the English voices.
  voices.py <Xtreme Legends iso> <linkdata folder> <out folder>     writes US/LINKSE.BIN, .IDX and JP/LINKSE.BIN, .IDX
Entry 2*bank is a bank's header, 2*bank+1 its sound."""
import hashlib,os,struct,sys
from concurrent.futures import ProcessPoolExecutor
from iso import ls
import se_bank
BANKS=[*range(0x33,0x39),*range(0x79,0x7F)]
def read(f,x,i,base=0): a,c,z,_=struct.unpack_from('<4I',x,16+16*i); f.seek((base+a)*2048); return f.read(z)
def make(hb): return se_bank.bank([(r,x) for r,x,_ in se_bank.disc(*hb)])
def main(iso,folder,out):
    if os.path.realpath(out)==os.path.realpath(folder): raise SystemExit('write to another folder')
    at={n:a for n,a,z in ls(iso)}; f=open(iso,'rb'); f.seek(at['LINKSE.IDX']*2048); x=f.read(6448); src=[(read(f,x,2*b,at['LINKSE.BIN']),read(f,x,2*b+1,at['LINKSE.BIN'])) for b in BANKS]
    with ProcessPoolExecutor(6) as p: new=dict(zip(BANKS,p.map(make,src)))
    assert all(struct.unpack_from('<H',h,2)[0]==12 for h,_ in new.values())
    for lang in('US','JP'):
        x=open('%s/%s/LINKSE.IDX'%(folder,lang),'rb').read(); f=open('%s/%s/LINKSE.BIN'%(folder,lang),'rb'); n=struct.unpack_from('<I',x,4)[0]; d=[read(f,x,i) for i in range(n)]
        if len({hashlib.md5(d[2*b+1]).digest() for b in BANKS})!=1: raise SystemExit(lang+': these banks are not the stand-ins; nothing changed')
        for b,(h,s) in new.items(): d[2*b],d[2*b+1]=h,s
        os.makedirs('%s/%s'%(out,lang),exist_ok=True); rows=[]; pos=0
        with open('%s/%s/LINKSE.BIN'%(out,lang),'wb') as g:
            for b in d: c=(len(b)+2047)//2048; g.write(b.ljust(c*2048,b'\0')); rows.append(struct.pack('<4I',pos,c,len(b),0)); pos+=c
        h=list(struct.unpack_from('<4I',x)); old=os.path.getsize('%s/%s/LINKSE.BIN'%(folder,lang))//2048; print(lang,'sectors',old,'->',pos,'header',h)
        h[2]=pos if h[2]==old else h[2]; open('%s/%s/LINKSE.IDX'%(out,lang),'wb').write(struct.pack('<4I',*h)+b''.join(rows))
if __name__=='__main__': main(*sys.argv[1:4])
