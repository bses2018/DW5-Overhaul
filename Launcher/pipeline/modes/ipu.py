import ctypes,struct,os
from PIL import Image
L=ctypes.CDLL(os.path.abspath(os.path.join(os.path.dirname(__file__),'c','ipu.dll')))
class Video:
    def __init__(s,x):
        assert x[:4]==b'ipu2'; s.x=x; s.size,s.w,s.h,s.n=struct.unpack_from('<IHHI',x,4)
    def frame(s,k):
        o,z=struct.unpack_from('<2I',s.x,16+8*k); W,H=(s.w+15)&~15,(s.h+15)&~15
        Y,U,V=(ctypes.create_string_buffer(q) for q in(W*H,W*H//4,W*H//4)); r=L.ipu_frame(s.x[o:o+z],z,W,H,Y,U,V)
        assert r>0,(k,r); assert s.x[o+r:o+r+4]==b'\0\0\1\xb0',(k,r,z)
        O=ctypes.create_string_buffer(W*H*3); L.ipu_rgb(Y,U,V,W,H,O); return Image.frombytes('RGB',(W,H),O.raw).crop((0,0,s.w,s.h))
