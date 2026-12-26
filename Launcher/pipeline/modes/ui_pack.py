"""Disc screen packs -> the PC's container of GT1G pictures. The PC release draws most of its interface from sheets 1.5 times the
disc's size, and the code of the missing modes already asks for that: its texture rectangles are 1.5 times the disc's for the sheets
listed in SCALE, and the disc's own for the others (sheets.py checks every rectangle). Each picture sits in a canvas of powers of two."""
import struct,sys
from packs import unlz,tim,palettes
from parts import xl
from parts_build import write_g1t,dxt5
from PIL import Image
def sections(d):
    if d[:4]==b'LZP2': d=unlz(d)
    n=struct.unpack_from('<I',d)[0]; s=struct.unpack_from('<%dI'%n,d,4); p=(4+4*n+15)//16*16; o=[]
    for z in s: o.append(d[p:p+16*z]); p+=16*z
    assert p==len(d),(p,len(d)); return o
def container(ss):
    b=struct.pack('<I',len(ss))+b''.join(struct.pack('<I',(len(s)+15)//16) for s in ss); b+=b'\0'*(-len(b)%16)
    return b+b''.join(s+b'\0'*(-len(s)%16) for s in ss)
def p2(n): return max(8,1<<(n-1).bit_length())
class Joined(float):
    """The scale of a frame whose middle, left and right piece lie side by side on the sheet; `cuts` are their borders on the disc.
    Enlarged as they lie, each would take in some of its wrong neighbour, and the middle, stretched six times, would show it as a seam.
    So the frame is put together first, as the game draws it, and taken apart again afterwards."""
    def __new__(c,scale,*cuts): o=super().__new__(c,scale); o.cuts=cuts; return o
    AIR=8
    def __getnewargs__(s): return (float(s),*s.cuts)
    def together(s,im):
        import numpy as np
        a,b,c,d=s.cuts; assert im.width==d; p=np.asarray(im.convert('RGBA')); p=np.concatenate([p[:,b:c],p[:,a:b],p[:,c:d]],1)
        return Image.fromarray(np.pad(p,((0,0),(s.AIR,s.AIR),(0,0)),'edge'),'RGBA')
    def apart(s,big):
        a,b,c,d=s.cuts; f=big.width/(d+2*s.AIR); o=Image.new('RGBA',(round(d*f),big.height)); x=s.AIR
        for u,v in((b,c),(a,b),(c,d)): o.paste(big.crop([round(q) for q in(x*f,0,(x+v-u)*f,big.height)]),(round(u*f),0)); x+=v-u
        return o
BOX,PLATE=Joined(1.5,0,32,128,224),Joined(1.5,0,16,48,80)  # speech box and name plate
# PC entry -> {section: 1.5, or the size it must have}
SCALE={0x87D:dict.fromkeys((0,1),1.5),0x880:dict.fromkeys(range(16,29),1.5),0x881:{**dict.fromkeys((7,*range(10,20),23,24,25),1.5),9:(720,720),10:PLATE,11:BOX},
       0x882:{2:PLATE,3:BOX},0x883:dict.fromkeys(range(15,20),1.5),0x884:{5:PLATE,6:BOX,7:1.5},0x885:{2:PLATE,3:BOX},
       0x888:dict.fromkeys((6,7,8),1.5)}
def size(im,scale): return scale if isinstance(scale,tuple) else (round(im.width*scale),round(im.height*scale))
def grow(im,to):
    """enlarge with the colours weighted by their alpha, so that no dark or white seam appears at the edges of a shape"""
    import numpy as np
    a=np.asarray(im.convert('RGBA'),np.float32)/255; al=a[...,3:]
    ch=lambda x: np.asarray(Image.fromarray(x).resize(to,Image.LANCZOS))
    A=ch(al[...,0]).clip(0,1); C=np.stack([ch(a[...,k]*al[...,0]) for k in range(3)],-1)/np.maximum(A,1/255)[...,None]
    plain=np.stack([ch(a[...,k]) for k in range(3)],-1); C=np.where(A[...,None]>1/64,C,plain)
    return Image.fromarray((np.dstack([C.clip(0,1),A])*255+.5).astype(np.uint8),'RGBA')
def picture(t,scale=1):
    """The disc keeps a picture's other looks (the chosen row, the grey one) as further palettes; the game takes them here from
    further textures of the same file, 0 if there is none."""
    return write_g1t([sheet(im,scale) for im in([tim(t,0,k) for k in range(palettes(t))] if isinstance(t,bytes) else [t])])
def sheet(im,scale=1):
    w,h=size(im,scale)
    if isinstance(scale,Joined): j=scale.together(im); im=scale.apart(grow(j,(round(j.width*scale),h)))
    elif (w,h)!=im.size: im=grow(im,(w,h))
    o=Image.new('RGBA',(p2(w),p2(h))); o.paste(im,(0,0))
    if w<o.width: o.paste(im.crop((w-1,0,w,h)).resize((min(4,o.width-w),h)),(w,0))      # carry the last column and row on, for filtering
    if h<o.height: o.paste(o.crop((0,h-1,o.width,h)).resize((o.width,min(4,o.height-h))),(0,h))
    return o.width,o.height,dxt5(o)
def lz_store(d):
    """a valid LZP2 file; dw5fmt.pack compresses"""
    import dw5fmt
    b=dw5fmt.pack(d); assert unlz(b)==d; return b
