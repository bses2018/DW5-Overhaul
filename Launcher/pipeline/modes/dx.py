"""Stands in for the memory dump that the original dx.py reads. The three number tables of the PC program that the two modes need
stand in the program of the US Xtreme Legends disc too; only the numbers of the motion files are others there, by a fixed step."""
import functools,hashlib,os,struct
from iso import ls
TABLES={0x694290:(0x31FCA0,106),0x6942FC:(0x3593D0,6),0x697E48:(0x312370,828)}     # PC address: address on the disc, bytes
STEP=172
SUMS={0x694290:'8a9711f5b74d',0x6942FC:'cf5c74a95a65',0x697E48:'866f90aa0f5f'}
@functools.lru_cache(None)
def table(a):
    iso=os.environ['DW5_XL_ISO']; at,size={n:(x,z) for n,x,z in ls(iso)}['SLUS_212.99']
    with open(iso,'rb') as f: f.seek(at*2048); d=f.read(size)
    va,n=TABLES[a]; at,rows=struct.unpack_from('<I',d,28)[0],struct.unpack_from('<H',d,44)[0]
    for i in range(rows):
        kind,off,start,_,z,_=struct.unpack_from('<6I',d,at+32*i)
        if kind==1 and start<=va<va+n<=start+z: b=bytearray(d[off+va-start:off+va-start+n]); break
    else: raise SystemExit('the program of this disc has no table at %x'%va)
    if a==0x697E48:
        for i in range(8,n,12): struct.pack_into('<h',b,i,struct.unpack_from('<h',b,i)[0]-STEP)
    if hashlib.sha1(b).hexdigest()[:12]!=SUMS[a]: raise SystemExit('the table at %x of this disc is not the known one'%va)
    return bytes(b)
def mem(a,n=4):
    for t,(_,size) in TABLES.items():
        if t<=a and a+n<=t+size: return table(t)[a-t:a-t+n]
    raise KeyError(hex(a))
