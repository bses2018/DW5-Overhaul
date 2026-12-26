import sys,struct,ctypes,re
sys.path[:0]=[__import__('os').path.dirname(__import__('os').path.dirname(__import__('os').path.abspath(__file__)))]
from parts import xl
from PIL import Image,ImageDraw
import dw5fmt
unlz=dw5fmt.unpack
def palettes(b,q=0):
    p=q+16; nc,it=struct.unpack_from('<H',b,p+14)[0],b[p+19]
    return max(1,nc//{4:16,5:256}[it]) if it in(4,5) else 1
def tim(b,q,k=0):
    """the picture at q in its palette k"""
    p=q+16; tot,cs,ims,hs,nc,pf,mm,ct,it,w,h=struct.unpack_from('<IIIHHBBBBHH',b,p)
    d=b[p+hs:p+hs+ims]; c=b[p+hs+ims:p+hs+ims+cs]
    if it in(4,5):
        z={4:16,5:256}[it]; n=min(z,nc or 256); pal=[c[4*i:4*i+4] for i in range(k*z,k*z+n)]
        if it==5 and not ct&0x80: pal=[pal[(i&~0x18)|((i&8)<<1)|((i&16)>>1)] for i in range(len(pal))]
        ix=d if it==5 else bytes(x for v in d for x in(v&15,v>>4)); pal=[bytes(x[:3])+bytes([min(255,x[3]*2)]) for x in pal]; pal+=[b'\0'*4]*(256-len(pal))
        return Image.frombytes('RGBA',(w,h),b''.join(pal[i] for i in ix[:w*h]).ljust(w*h*4,b'\0'))
    if it==3: return Image.frombytes('RGBA',(w,h),d[:w*h*4])
    if it==2: return Image.frombytes('RGB',(w,h),d[:w*h*3]).convert('RGBA')
    return Image.new('RGBA',(w,h),(255,0,255,255))
def tims(b): return [m.start() for m in re.finditer(b'TIM2\x04',b)]
def sheet(i,path,cell=190,cols=8,maxn=40,skip=0):
    d=xl(i); d=unlz(d) if d[:4]==b'LZP2' else d; q=tims(d); print(i,len(d),'%d pictures'%len(q),' '.join('%x'%x for x in struct.unpack_from('<12I',d)))
    q=q[skip:skip+maxn]; o=Image.new('RGB',(cols*cell,((len(q)+cols-1)//cols)*cell),(90,60,120)); dr=ImageDraw.Draw(o)
    for k,p in enumerate(q):
        im=tim(d,p); s=im.size; im.thumbnail((cell-4,cell-16)); bg=Image.new('RGBA',im.size,(40,40,40,255)); bg.alpha_composite(im); X,Y=k%cols*cell,k//cols*cell
        o.paste(bg.convert('RGB'),(X,Y+12)); dr.text((X,Y),'%d %dx%d'%(k+skip,*s),fill=(255,255,255))
    o.save(path)
if __name__=='__main__':
    for a in sys.argv[2:]: sheet(int(a),'%s/pk%s.png'%(sys.argv[1],a))
