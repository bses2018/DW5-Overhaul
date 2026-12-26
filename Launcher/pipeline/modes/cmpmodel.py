import sys as _s, types as _t
_s.modules.setdefault("lzp2", _t.ModuleType("lzp2"))  # only the parsers are used, on data already unpacked
import sys,struct,math,collections
import os
sys.path[:0]=[os.path.join(os.path.dirname(os.path.abspath(__file__)),'dw6',x) for x in('weapon','anim','ps2')]
from parts import xl
from lib import pc
import ps2_wmodel as P, g1m_write as G, g1m_skel as S, ps2_skel as K
def rest_world(sk):
    out={}; bs=sk['bones']
    def go(i):
        if i in out: return out[i]
        b=bs[i]; L=K.euler_to_mat(*b['rest_euler'])
        if b['parent']<0 or b['parent']>=len(bs): out[i]=(L,list(b['rest_pos']))
        else:
            R,t=go(b['parent']); o=K.mat_vec(R,b['rest_pos']); out[i]=(K.mat_mul(R,L),[t[k]+o[k] for k in range(3)])
        return out[i]
    return [go(i) for i in range(len(bs))]
P.rest_world=rest_world
def ps2(i):
    d=xl(i); sk,gr=P.parse(d); P.bind_vertices(sk,gr); return d,sk,gr
def bbox(p): return [round(min(q[k] for q in p),1) for k in range(3)]+[round(max(q[k] for q in p),1) for k in range(3)]
if __name__=='__main__':
    for x in (770,775,1487,1507,1508,1537,1549,1569):
        d,sk,gr=ps2(x); vs=[v for g in gr for b in g['batches'] for v in b['verts']]
        end=struct.unpack_from('<I',d,8)[0]+16+sum(16+g['qwc']*16 for g in gr)
        print('XL',x,'bones',sk['count'],'groups',len(gr),'batches',sum(len(g['batches']) for g in gr),'verts',len(vs),dict(collections.Counter(b['layout'] for g in gr for b in g['batches'])),'read to',end,'of',len(d))
        if vs: print('   bbox',bbox([v['bind_pos'] for v in vs]),'disagree %.3g'%max(v['bind_dev'] for v in vs),'influences',dict(collections.Counter(len(v['bones']) for v in vs)),'max bone',max(b for v in vs for b,w in v['bones']))
