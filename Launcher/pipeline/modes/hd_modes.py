"""Destiny and Edit Mode in high resolution: every picture of their files, enlarged from the disc's own ones, as build/hd/<crc>_<w>x<h>.dds.
The same way as the menu words (hd_labels.py), but photographs, papers and figures keep all the detail the upscaler gives them.
Run it after the files are made (editor_files.py, mode_files.py build); the names go to build/hd_modes.txt, which hd_labels.py spares.
  hd_modes.py <realesrgan-ncnn-vulkan.exe>"""
import os,sys,time,zlib
from ui_pack import *
from destiny_list import raw,secs,PIECES
import hd_labels as hd
import hd_run as R
from PIL import Image,ImageFilter
K=4; LIST=os.path.join(R.ROOT,'hd_modes.txt')
DISC=((0x87D,36),(0x87E,38),(0x880,74),(0x881,65),(0x882,66),(0x883,67),(0x884,68),(0x885,69),(0x886,70),(0x888,72))
FIGURE={(0x881,2),(0x886,0),(0x881,9),(0x881,12),(0x881,13),(0x880,21),(0x880,22),(0x881,20),(0x881,21),(0x881,22)}
def jobs():
    """(PC entry, section, palette, picture of the disc, scale)"""
    seen=set()
    for e,x in DISC:
        d=raw(x); k=PIECES.get(x,1); z=len(d)//k
        for p in range(k):
            b=d[p*z:(p+1)*z]
            for i,t in enumerate([b] if x==70 else secs(b)[0]):
                if t[:4]!=b'TIM2' or (e,i,t) in seen: continue
                seen.add((e,i,t))
                for q in range(palettes(t)): yield e,i,q,t,SCALE.get(e,{}).get(i,1)
def photo(e,i,im):
    a=im.getchannel('A'); return (e,i) in FIGURE or a.getextrema()[0]>250 or sum(a.histogram()[250:])>.9*im.width*im.height
def detailed(im,factor):
    size,box=im.size,hd.filled(im); im=im.crop(box); p=os.path.join(hd.CACHE,'out',hd.name_of(im)); c=Image.open(p+'_c.png').convert('RGB'); a=Image.open(p+'_a.png').convert('L').point([max(0,min(255,round((v-3)*255/249))) for v in range(256)])
    c.putalpha(a); g=4*hd.PAD; c=c.crop((g,g,c.width-g,c.height-g)); o=Image.new('RGBA',(size[0]*4,size[1]*4),(0,0,0,0)); o.paste(c,(box[0]*4,box[1]*4))
    return o if factor==(4,4) else hd.enlarge(o,(factor[0]/4,factor[1]/4))
def ready():
    """The sheets with words for hd_labels.words (relabel.py), which sets them again from outlines."""
    got={}
    for e,i,q,t,scale in jobs(): got.setdefault((e,i),[]).append(tim(t,0,q).convert('RGBA'))
    hd.words.extra(got); hd.words.rows()
def one(j):
    e,i,q,t,scale,final=j; im=tim(t,0,q); w,h=size(im,scale); f=(K*w/im.width,K*h/im.height)
    if im.getchannel('A').getextrema()[1]==0: return None
    joined=isinstance(scale,Joined); src=scale.together(im) if joined else im
    if not final: hd.ask(src,f); return None
    if not hd.words.EXTRA: ready()  # once in each process
    W,H,data=sheet(im,scale); L=(detailed if photo(e,i,im) else hd.large)(src,f); L=scale.apart(L) if joined else L; w,h=w*K,h*K; assert L.size==(w,h),(hex(e),i,L.size,w,h)
    o=Image.new('RGBA',(W*K,H*K)); o.paste(L,(0,0)); m=4*K
    if w<o.width: o.paste(L.crop((w-1,0,w,h)).resize((min(m,o.width-w),h)),(w,0))
    if h<o.height: o.paste(o.crop((0,h-1,o.width,h)).resize((o.width,min(m,o.height-h))),(0,h))
    return hd.save(o,zlib.crc32(data),W,H)
def page(j):
    """The eight pages at the start of Destiny Mode: frames of a film, held as DXT1."""
    k,final=j; from video import Video,frame_g1t
    im=Video(secs(raw(65))[0][1]).frame(k).convert('RGBA'); f=(K*512/im.width,K*512/im.height)
    if not final: hd.ask(im,f); return None
    small=im.convert(Video(secs(raw(65))[0][1]).frame(k).mode); small=small if small.size==(512,512) else small.resize((512,512),Image.BICUBIC)
    big=detailed(im,f); size=big.size; m=Image.new('L',size); m.paste(255,[v*K for v in(15,103,257,423)])  # small photographs: the upscaler takes heads off
    big.paste(im.resize(size,Image.LANCZOS),(0,0),m.filter(ImageFilter.GaussianBlur(4)))
    return hd.save(big,zlib.crc32(frame_g1t(small)),512,512)
if __name__=='__main__':
    tool,t0=sys.argv[1],time.time(); J=list(jobs()); IN,OUT=(os.path.join(hd.CACHE,d) for d in('in','out'))
    for d in(hd.OUT,IN,OUT): os.makedirs(d,exist_ok=True)
    R.tell(group='destiny'); R.wait(hd.CACHE); R.room(); ready(); R.tell(work='letters',part=1)
    with R.Pool(3) as ex:
        list(ex.map(one,[(*j,False) for j in J],chunksize=8)); list(ex.map(page,[(k,False) for k in range(8)])); n=len(hd.tidy()); print(len(J),'pictures,',n,'files to enlarge',round(time.time()-t0),'s',flush=True)
        if n:
            hd.enlarged(tool); print(round(time.time()-t0),'s',flush=True)
        R.wait(hd.CACHE)
        def told(x):
            for i,n in enumerate(x):
                if i%10==0: R.tell(work='lay',part=i/len(J))
                yield n
        names=sorted({x for x in told(ex.map(one,[(*j,True) for j in J],chunksize=4)) if x}|set(ex.map(page,[(k,True) for k in range(8)])))
    old=set(open(LIST).read().split()) if os.path.exists(LIST) else set()
    for n in old-set(names):
        if os.path.exists(os.path.join(hd.OUT,n)): os.remove(os.path.join(hd.OUT,n))
    open(LIST,'w').write('\n'.join(names)); print(len(names),'files, %.0f MB, %.0f s'%(sum(os.path.getsize(os.path.join(hd.OUT,n)) for n in names)/1e6,time.time()-t0)); R.tell(done='modes',pictures=len(names))
