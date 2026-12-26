"""Disc ipu2 video -> GT1G with one DXT1 texture per frame, the PC's way of holding short films."""
import ctypes,struct
from PIL import Image
from ipu import Video,L
def frame_g1t(im):
    o=ctypes.create_string_buffer(im.width*im.height//2); L.dxt1(im.tobytes(),im.width,im.height,o); return o.raw
def convert(x,size):
    v=Video(x); w,h=size; n=v.n; tab=[]; out=[]; pos=4*n
    for k in range(n):
        im=v.frame(k); im=im.resize(size,Image.BICUBIC) if im.size!=size else im
        d=bytes([0x10,6,(w.bit_length()-1)|(h.bit_length()-1)<<4,0,0x11,0x11,1,0])+frame_g1t(im); tab.append(pos); out.append(d); pos+=len(d)
    return b'GT1G0300'+struct.pack('<4I',24+pos,24,n,2)+struct.pack('<%dI'%n,*tab)+b''.join(out)
