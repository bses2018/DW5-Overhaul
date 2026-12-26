"""All body parts of the officer editor: disc 1487-1690 -> PC entries 2199-2402 (files in a folder, <pc entry>.bin)."""
import os
from conv import *
from tex import g1t
CURVE=[(0,0),(32,12),(64,30),(96,52),(128,100),(160,160),(192,190),(224,205),(255,225)]   # brightness -> shine, middle of 7 officers
def curve(l):
    for (a,b),(c,d) in zip(CURVE,CURVE[1:]):
        if l<=c: return b+(d-b)*(l-a)//(c-a)
SHINE=[curve(l) for l in range(256)]
def dxt5(im):
    b=io.BytesIO(); im.save(b,'DDS',pixel_format='DXT5'); d=b.getvalue()[128:]; assert len(d)==im.width*im.height; return d
def write_g1t(ims):
    out=[]; n=len(ims); pos=4*n; tab=[]
    for w,h,data in ims:
        tab.append(pos); out.append(bytes([0x10,8,(w.bit_length()-1)|(h.bit_length()-1)<<4,0,0,0x10,0x21,0])+data); pos+=8+len(data)
    return b'GT1G0300'+struct.pack('<4I',24+pos,24,n,2)+struct.pack('<%dI'%n,*tab)+b''.join(out)
SIZE={'face':(256,256),'hair':(256,256),'head':(256,128),'body':(256,512),'legs':(256,512)}
def group(r): return 'face' if r<20 else 'hair' if r<50 else 'head' if r<62 else 'body' if r<82 else 'legs'
def texture(d,g):
    ims=[]
    for t in tm3(d):
        im=image(t).resize(SIZE[g],Image.LANCZOS); a=im.convert('RGB').convert('L').point(SHINE)
        sh=Image.new('RGBA',im.size,(0,0,0,0)); sh.putalpha(a)
        for q in (im,sh): ims.append((q.width,q.height,dxt5(q)))
    return write_g1t(ims)
def skin_mask(d):
    """texels that keep a skin colour in every colour choice"""
    t=tm3(d); w,h=t[0][:2]; P=[q[2] for q in t]
    def skin(c): r,g,b=c[:3]; return r>70 and r>g*1.15 and g>b*1.05 and r<b*3.2
    ok=[len(P)>1 and all(skin(p[i]) for p in P) and max(max(p[i][k] for p in P)-min(p[i][k] for p in P) for k in range(3))<30 for i in range(256)]
    return w,h,ok,t[0][3]
def kinds(g,td,vs):
    if g=='hair': return lambda V,t,c:'hair'
    if g=='face':
        def f(V,t,c):
            u=sum(V[k][2][0] for k in t)/3; v=sum(V[k][2][1] for k in t)/3
            return 'hair' if c else 'eye' if u>.75 and v<1/3 else 'mouth' if .33<u<.75 and v>.83 else 'skin'
        return f
    w,h,ok,ix=skin_mask(td)
    def f(V,t,c):
        n=0; uv=[V[k][2] for k in t]
        pts=[(sum(a*q[0] for a,q in zip(m,uv)),sum(a*q[1] for a,q in zip(m,uv))) for m in((.34,.33,.33),(.6,.2,.2),(.2,.6,.2),(.2,.2,.6))]
        for u,v in pts: n+=ok[ix[min(h-1,max(0,int(v*h)))*w+min(w-1,max(0,int(u*w)))]]
        return 'skin' if n>=3 else 'cloth'
    return f
def files(sex):
    """(offset in the 102, kind, texture offset)"""
    for r in range(102):
        g=group(r); q=(r-20)%3 if g=='hair' else (r%2)*2
        yield r,g,q
def make(sex):
    base=1487+102*sex; out=[]
    for r,g,q in files(sex):
        d=xl(base+r)
        if not d: out.append((r,g,'empty',b'')); continue
        if q==2: b=texture(d,g); out.append((r,g,'tex',b)); continue
        td=xl(base+r+(2-q if g=='hair' else 1)); 
        if not td: td=xl(base+20+2)
        w,h=struct.unpack_from('<2I',td,4); vs=(1<<(h-1).bit_length())/h
        M,b,(V,T,J)=model(base+r,base,vs,kinds(g,td,vs)); assert max(v[2][1] for v in V)<=1.01,(r,max(v[2][1] for v in V)); out.append((r,g,'model',b))
    return sex,out
if __name__=='__main__':
    for i in (544,1104,1050):  # the writer gives the game's own files back
        d=pc(i); T=g1t(d); assert write_g1t([(t[0],t[1],t[4]) for t in T])==d,i
    dst='modes_out/parts'; os.makedirs(dst,exist_ok=True)
    from concurrent.futures import ProcessPoolExecutor
    with ProcessPoolExecutor(2) as ex:
        for sex,out in ex.map(make,(0,1)):
            tot=0
            for r,g,k,b in out: open('%s/%d.bin'%(dst,2199+102*sex+r),'wb').write(b); tot+=len(b)
            from collections import Counter; print(('men','women')[sex],Counter((g,k) for r,g,k,b in out),tot,'bytes')
