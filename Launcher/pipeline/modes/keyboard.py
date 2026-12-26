"""0x889, the name entry: frame, five tabs (dim and lit), "Name". The disc has no such pictures (its keyboard is another one)."""
import sys
sys.path[:0]=[__import__('os').path.dirname(__import__('os').path.dirname(__import__('os').path.abspath(__file__)))]
from ui_pack import *
import textures as T
TABS=['Letters','Space','Delete','Clear','Done']
def tabs(style):
    o=Image.new('RGBA',(88,120),(0,0,0,0))
    for k,t in enumerate(TABS): o=T.merge(o,T.label(o.size,t,style,(2,24*k+1,86,24*k+23),None,'center',17,80))
    return o
def pictures():
    from tm3 import tm3
    frame=tim(sections(xl(74))[29],0); assert frame.size==(48,48)
    name=T.label((64,20),'Name','white',(2,0,62,20),None,'left',16,58)
    return [frame,tabs('silver'),tabs('gold'),name]
if __name__=='__main__':
    P=pictures(); open('modes_out/files/2185.bin','wb').write(container([picture(p) for p in P]))
    w=Image.new('RGB',(88*2*3+48*3+64*3,360),(60,40,30)); x=0
    for p in P: q=p.resize((p.width*3,p.height*3),Image.LANCZOS); w.paste(q,(x,0),q); x+=q.width
    w.save(sys.argv[1])
