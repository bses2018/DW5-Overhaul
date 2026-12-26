"""Music of Edit and Destiny Mode. The PC release numbers its music as the Xtreme Legends disc does, but holds one and the
same 5-second jingle under the numbers only those modes use: 0x33 (Edit), 0x34, 0x35, 0x36, 0x49 (Destiny). This makes the
real tracks from the player's disc. The game's number N is row N+1 of the index file; row 0 is the header.
  bgm.py <Xtreme Legends iso> <linkdata folder> <out folder>    writes LINKBGM.BIN and LINKBGM.IDX
Needs the soundfile package (Ogg Vorbis)."""
import sys,struct,os,shutil,hashlib
from concurrent.futures import ProcessPoolExecutor
import numpy as np
F=((0,0),(60,0),(115,-52),(98,-55),(122,-60))
def adpcm(b,n,ch):
    """one channel: 16-byte blocks, the channels take turns"""
    o=[0]*(28*n); a=c=0; k=0
    for i in range(n):
        p=2048+32*i+16*ch; h=b[p]; s=h&15; f,g=F[min(h>>4,4)]
        for x in b[p+2:p+16]:
            for v in(x&15,x>>4):
                if v>7: v-=16
                t=((v<<12)>>s)+((a*f+c*g+32)>>6)
                t=-32768 if t<-32768 else 32767 if t>32767 else t
                c=a; a=t; o[k]=t; k+=1
    return np.array(o,np.float32)/32768
def head(b):
    z,rate,ch,step,n,loop=struct.unpack_from('<6I',b)
    if(z,ch,step)!=(2048,2,16): raise SystemExit('unknown music format')
    return rate,n,(loop-1)*28
def pcm(b):
    rate,n,loop=head(b); x=np.stack([adpcm(b,n,0),adpcm(b,n,1)],1)
    if rate!=44100:                     # every track of the PC release has 44100
        m=round(len(x)*44100/rate); y=np.fft.rfft(x,axis=0)[:m//2+1]
        y=np.pad(y,((0,m//2+1-len(y)),(0,0))); x=np.fft.irfft(y,m,axis=0)*(m/len(x)); loop=round(loop*44100/rate)
    return np.clip(x,-1,1).astype(np.float32),loop
def ogg(x):
    import soundfile as sf,io
    f=io.BytesIO()
    with sf.SoundFile(f,'w',44100,2,format='OGG',subtype='VORBIS') as o:
        for i in range(0,len(x),4096): o.write(x[i:i+4096])   # one large write overflows libsndfile's stack
    return f.getvalue()
def flip(b): return bytes(v^i for i,v in enumerate(b[:256]))+b[256:]
def kovs(o,loop): return struct.pack('<4sII20x',b'KOVS',len(o),loop)+flip(o)
def track(b):
    x,loop=pcm(b); return kovs(ogg(x),loop)
class Disc:
    def __init__(s,iso):
        from iso import ls
        at={n:a for n,a,z in ls(iso)}; s.f=open(iso,'rb'); s.base=at['LINKBGM.BIN']
        s.f.seek(at['LINKBGM.IDX']*2048); s.x=s.f.read(1200)
    def __getitem__(s,i): a,c,z,_=struct.unpack_from('<4I',s.x,16*i); s.f.seek((s.base+a)*2048); return s.f.read(z)
def pc(folder):
    x=open(folder+'/LINKBGM.IDX','rb').read(); f=open(folder+'/LINKBGM.BIN','rb'); o=[x[:16]]
    for i in range(1,len(x)//16): a,c,z,_=struct.unpack_from('<4I',x,16*i); f.seek(a*2048); o.append(f.read(z))
    return x,o
def main(iso,folder,out):
    x,t=pc(folder); names=[hashlib.md5(b).digest() for b in t]
    todo=[i for i in range(1,len(t)) if names.count(names[i])>1]     # the stand-ins are the only repeats
    if not todo: raise SystemExit('nothing to replace: this LINKBGM already has all its music')
    d=Disc(iso)
    with ProcessPoolExecutor(5) as p: new=dict(zip(todo,p.map(track,[d[i] for i in todo])))
    os.makedirs(out,exist_ok=True)
    if os.path.realpath(out)==os.path.realpath(folder): raise SystemExit('write to another folder')
    idx=[x[:16]]; at=0
    with open(out+'/LINKBGM.BIN','wb') as f:
        for i in range(1,len(t)):
            b=new.get(i,t[i]); n=(len(b)+2047)//2048; f.write(b.ljust(n*2048,b'\0')); idx.append(struct.pack('<4I',at,n,len(b),0)); at+=n
    h=list(struct.unpack('<4I',x[:16])); 
    old=os.path.getsize(folder+'/LINKBGM.BIN')//2048
    print('header',[hex(v) for v in h],'old sectors',old,'new',at)
    h[2]=at if h[2]==old else h[2]; idx[0]=struct.pack('<4I',*h)
    open(out+'/LINKBGM.IDX','wb').write(b''.join(idx)); print('replaced (the game\'s numbers)',{hex(i-1):len(b) for i,b in new.items()})
if __name__=='__main__': main(*sys.argv[1:4])
