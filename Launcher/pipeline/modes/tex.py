import sys,struct; sys.path.insert(0,'.')
from lib import pc
from PIL import Image
def g1t(d,base=0):
    sz,to,n=struct.unpack_from('<III',d,base+8); 
    offs=struct.unpack_from('<%dI'%n,d,base+to); out=[]
    for k,o in enumerate(offs):
        p=base+to+o; h=d[p:p+8]; w=1<<(h[2]&15); H=1<<(h[2]>>4); f=h[1]
        end=base+(to+offs[k+1] if k+1<n else sz); body=d[p+8:end]; out.append((w,H,f,h.hex(),body))
    return out
def img(w,h,f,body):
    r=len(body)/(w*h)
    if f in(6,0x10): return Image.frombytes('RGBA',(w,h),body[:w*h//2],'bcn',1)
    if f==7: return Image.frombytes('RGBA',(w,h),body[:w*h],'bcn',2)
    if f==8: return Image.frombytes('RGBA',(w,h),body[:w*h],'bcn',3)
    if len(body)>=4*w*h: return Image.frombytes('RGBA',(w,h),body[:4*w*h],'raw','BGRA')
    if len(body)>=2*w*h: return Image.frombytes('RGB',(w,h),body[:2*w*h],'raw','BGR;16').convert('RGBA')
    if len(body)>=w*h: return Image.frombytes('L',(w,h),body[:w*h]).convert('RGBA')
if __name__=='__main__':
  for i in (0,9,10,11,13,17,18,19,20,21,22,12,23,24):
    d=open('img/%d.bin'%i,'rb').read() if i not in(12,23,24) else pc(i)
    p=0;c=0;info=[]
    while (p:=d.find(b'GT1G0300',p))>=0:
        try:
            for t in g1t(d,p):
                info.append((t[0],t[1],t[2],round(len(t[4])/(t[0]*t[1]),2)))
                im=img(*t[:3],t[4])
                if im and c<24 and (i!=12):
                    im.save('img/%d_%02d.png'%(i,c))
                c+=1
        except Exception as x: info.append(repr(x)[:60])
        p+=8
    print(i,len(info),info[:12])
