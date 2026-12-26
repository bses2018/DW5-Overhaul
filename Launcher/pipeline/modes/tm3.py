import struct
from PIL import Image
def tm3(d):
    """one (w, h, palette of 256 (r,g,b,a raw), index bytes) per palette of a disc 'tm3 ' texture.
    Pixels are linear 8-bit; the palette is uploaded in the PS2's CSM1 order, 16 (or 2 x 16) wide."""
    assert d[:4]==b'tm3 '
    w,h,q,n=struct.unpack_from('<4I',d,4); cw,=struct.unpack_from('<I',d,20); ix=d[160:160+w*h]; out=[]; p=160+w*h; size=112+cw*16*4
    for k in range(n):
        c=d[p+112:p+size]; at=lambda x,y:tuple(c[4*(y*cw+x):4*(y*cw+x)+4])
        for col in range(cw//16):   # entry i sits at column (i&7)+8*(i>>4&1), row 2*(i>>5)+(i>>3&1)
            out.append((w,h,[at(16*col+(i&7)+8*(i>>4&1),2*(i>>5)+(i>>3&1)) for i in range(256)],ix))
        p+=size
    assert p==len(d),(p,len(d)); return out
def image(t):
    """RGBA, PS2 alpha 0x80 = 255"""
    w,h,pal,ix=t; q=[c[:3]+(min(255,c[3]*255//128),) for c in pal]; return Image.frombytes('RGBA',(w,h),b''.join(bytes(q[i]) for i in ix))
