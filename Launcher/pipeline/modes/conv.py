"""Disc (Xtreme Legends) skinned body model + texture -> PC _M1G0300 + GT1G0300, by the rules of the officers both versions have.

skeleton   disc bones 0-60, then the bones from count2 on, then joint 98 (parent 67, at hip height * 1.12975, axes turned)
vertices   56 bytes, 3 influences with the last weight left out (1 - sum), both texture coordinates the same
bones      a vertex on a dropped bone (61 .. count2-1) follows that bone's parent, as in the PC's Taishi Ci-type files
submeshes  at most 24 bones each; disc groups 0-1 solid, 2-3 cut-out
texture    per colour: the picture, then a black one whose alpha is the shine mask"""
import io,math,struct,sys
from cmpmodel import *
import g1m_skinned as W
from tm3 import tm3,image
from PIL import Image
f32=W.f32
ATTRS=[(0,0,2,0,0),(0,12,1,1,0),(0,20,5,2,0),(0,24,2,3,0),(0,36,13,10,0),(0,40,1,5,0),(0,48,1,5,1)]
def light(a,spec,power): return {'a':[1.0]*4+[f32(x) for x in a],'flags':273,'spec':[f32(x) for x in spec],'power':float(power),'b':[0.0]*3,'tail':(65535,0)}
LIGHT={'gold':light((.5,.45,.2),(1.65,1.55,1.35),50),'metal':light((.5,.5,.5),(1.75,1.75,1.75),50),'cloth':light((.5,.5,.5),(.7,.7,.7),10),
       'skin':light((.6,.55,.475),(.1,.075,.05),10),'eye':light((.45,.4,.45),(1.25,1.2,1.25),120),'mouth':light((.475,.45,.45),(.1,.075,.075),100),
       'hair':light((.4,.35,.35),(1.2,1.15,1.15),100)}
MAXPAL=24
def bone_map(sk):
    """disc bone -> (PC joint) for a skeleton with the full 37-bone tail"""
    n,n2=sk['count'],sk['count2']; assert n-n2==37,(n,n2)
    m={b:b for b in range(61)}; m.update({b:b-n2+61 for b in range(n2,n)}); return m
def skeleton(sk):
    """99 PC joints from a disc skeleton that has the whole rig"""
    m=bone_map(sk); J=[None]*99
    import ps2_skel as K
    for b,j in m.items():
        r=sk['bones'][b]; q=K.euler_to_quat(*r['rest_euler']); par=r['parent']
        while par>=0 and par not in m: par=sk['bones'][par]['parent']
        J[j]={'scale':[1.0]*3,'parent':m[par] if par>=0 else -1,'rot':[f32(q[0]),f32(-q[1]),f32(-q[2]),f32(q[3])],'pos':[f32(r['rest_pos'][0]),f32(-r['rest_pos'][1]),f32(-r['rest_pos'][2])]}
    hip=J[0]['pos'][1]; w=world(J[:98]); R,t=w[67]; d=[0-t[0],hip*1.129748-t[1],0-t[2]]; Rt=W.transpose(R)
    J[98]={'scale':[1.0]*3,'parent':67,'rot':mat_quat(W.mmul(Rt,W.qmat((.5,.5,.5,.5)))),'pos':[f32(x) for x in W.mvec(Rt,d)]}
    return J
def mat_quat(m):
    w=math.sqrt(max(0,1+m[0][0]+m[1][1]+m[2][2]))/2
    return [f32((m[2][1]-m[1][2])/4/w),f32((m[0][2]-m[2][0])/4/w),f32((m[1][0]-m[0][1])/4/w),f32(w)]
def world(J):
    out={}
    def go(i):
        if i in out: return out[i]
        R=W.qmat(J[i]['rot']); p=J[i]['parent']
        if p<0: out[i]=(R,list(J[i]['pos']))
        else:
            A,t=go(p); o=W.mvec(A,J[i]['pos']); out[i]=(W.mmul(A,R),[t[k]+o[k] for k in range(3)])
        return out[i]
    return [go(i) for i in range(len(J))]
def triangles(sk,groups,hip,vscale,root=None):
    """welded vertices (pos,nrm,uv,((joint,w),..)) and [(tri, cut-out)]"""
    m=root['map']; par=root['parent']; keys={}; V=[]; T=[]
    for gi,g in enumerate(groups):
        for b in g['batches']:
            ids=[]
            for v in b['verts']:
                a={}
                for bn,w,*_ in v['infl']:
                    j=par(bn); a[j]=a.get(j,0)+w
                infl=sorted(((j,w) for j,w in a.items() if w>1e-4),key=lambda q:(-q[1],q[0])); assert len(infl)<=3,len(infl)
                s=sum(w for j,w in infl); p,n=v['bind_pos'],v['bind_nrm']; ln=math.hypot(*n[:3]) or 1
                k=(tuple(f32(c) for c in (p[0],-p[1]-hip,-p[2])),tuple(f32(c/ln) for c in (n[0],-n[1],-n[2])),(f32(v['uv'][0]),f32(v['uv'][1]*vscale)),tuple((j,f32(w/s)) for j,w in infl))
                if k not in keys: keys[k]=len(V); V.append(k)
                ids.append(keys[k])
            kind=b['prim']&7; assert kind in(3,4),kind
            for i in range(2,len(ids)):
                if kind==4 and b['verts'][i]['adc'] or kind==3 and i%3!=2: continue
                t=(ids[i-2],ids[i-1],ids[i])
                if len({V[k][0] for k in t})<3: continue
                if G._orient_ok(t,V)<0: t=(t[0],t[2],t[1])
                T.append((t,gi>=2))
    return V,T
def build(joints,V,T,kinds):
    """kinds[i] = name of the light of triangle i"""
    wj=world(joints); hip=joints[0]['pos'][1]; mmi={}; mm=[]
    vb=[];ib=[];lay=[];pals=[];subs=[];lights=[];ents=[]
    for cut in(False,True):
        sel=[i for i,t in enumerate(T) if t[1]==cut]
        if not sel: continue
        verts=[];vmap={};idx=[];ids=[];n=len(vb)
        for kind in sorted({kinds[i] for i in sel},key=list(LIGHT).index):
            todo=[(T[i][0],frozenset(j for k in T[i][0] for j,w in V[k][3])) for i in sel if kinds[i]==kind]
            while todo:      # one submesh per palette: start with the first triangle left, add those that need the fewest new bones
                pal=set(); take=[]; rest=todo
                while True:
                    fit=[x for x in rest if x[1]<=pal]
                    if fit: take+=fit; rest=[x for x in rest if not x[1]<=pal]
                    if not rest: break
                    best=min(rest,key=lambda x:len(x[1]-pal))
                    if len(pal|best[1])>MAXPAL: break
                    pal|=best[1]
                todo=rest; P=sorted(pal); slot={j:k for k,j in enumerate(P)}; pi=len(pals)
                for j in P:
                    if j not in mmi: R,t=wj[j]; mmi[j]=len(mm); mm.append([f32(c) for c in W.mm1g_of(R,[t[0],t[1]-hip,t[2]])])
                pals.append([(mmi[j],0,j) for j in P]); tr=[]
                for t,_ in take:
                    q=[]
                    for k in t:
                        p,nr,uv,infl=V[k]; ix=tuple(3*slot[j] for j,w in infl); ix+=(0,)*(4-len(ix)); w=[x for j,x in infl]+[0,0]
                        key=(p,nr,uv,(w[0],w[1]),ix)
                        if key not in vmap: vmap[key]=len(verts); verts.append(key)
                        q.append(vmap[key])
                    tr.append(tuple(q))
                st=G.build_strip(tr); lo,hi=min(st),max(st)
                ids.append(len(subs)); subs.append([0x3D if cut else 0x35,n,pi,len(lights),2,0,int(cut),n,1,4,lo,hi-lo+1,len(idx),len(st)]); idx+=st
            lights.append(LIGHT[kind])
        data=[{(0,0):p,(1,0):w,(2,0):ix,(3,0):nr,(10,0):(255,)*4,(5,0):uv,(5,1):uv} for p,nr,uv,w,ix in verts]; assert len(verts)<65536
        vb.append({'unk':0,'stride':56,'count':len(verts),'data':G.encode_vertices(data,{'attrs':ATTRS},56)}); ib.append({'bits':16,'idx':idx}); lay.append({'refs':[n],'attrs':list(ATTRS)}); ents.append((cut,ids))
    P=[v[0] for v in V]; box=[min(p[k] for p in P) for k in range(3)]+[max(p[k] for p in P) for k in range(3)]
    mat=lambda k:{'hdr':[0,2,1,1],'tex':[[0,0,1,k,4,4],[1,1,0,2,4,4]]}
    gm={'platform':b'DX9\0','unk':0,'bbox':box,'sections':[(0x10001,{'head':0,'blocks':lights}),(0x10002,[mat(0),mat(1)]),(0x10003,{'n':1,'raw':b'\0'*4}),(0x10004,vb),(0x10005,lay),(0x10006,pals),(0x10007,ib),(0x10008,subs),
        (0x10009,[{'h':[0,None,None],'n_opaque':sum(not c for c,_ in ents),'n_alpha':sum(c for c,_ in ents),'entries':[{'name':b'STD'+b'\0'*13,'type':0,'ext':-1,'ids':i} for c,i in ents]}])]}
    sm={'flags':1,'layers':1,'x':0,'index':[],'gap':struct.pack('<I',98),'joints':[dict(j,pos=list(j['pos'])+[1.0]) for j in joints]}
    m={'version':b'0300','hdr_unk':61,'chunks':[['FM1G',b'0200',None],['SM1G',b'0300',sm],['MM1G',b'0200',mm],['GM1G',b'0300',gm]]}
    m['chunks'][0][2]=G.fm1g_counts(m)[:31]; return m
def model(x,ref,vscale=1.0,kind=None):
    """disc entry x on the skeleton of disc entry ref. kind(V, triangle, cut) -> light name. Returns (parsed model, bytes)"""
    d,sk,gr=ps2(x); R=ps2(ref)[1] if ref!=x else sk; J=skeleton(R); full=bone_map(R); n2=sk['count2']; B=sk['bones']; short=sk['count']-n2==36
    m={b:b for b in range(61)}
    # the men's hair, headgear, clothes and legs lack one bone of the tail: the one between the head (21) and the face
    for b in range(n2,sk['count']): m[b]=b-n2+61+(1 if short and b-n2>=5 else 0)
    def par(b):
        while b not in m: b=B[b]['parent']
        return m[b]
    V,T=triangles(sk,gr,J[0]['pos'][1],vscale,{'map':m,'parent':par})
    M=build(J,V,T,[kind(V,t,c) if kind else ('hair' if c else 'cloth') for t,c in T]); return M,G.write(M),(V,T,J)
