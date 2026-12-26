"""Sound banks: the disc's (IECS header + Sony ADPCM) and the PC's (header + Microsoft IMA ADPCM, mono, blocks of 512 bytes)."""
import struct
import numpy as np
F=((0,0),(60,0),(115,-52),(98,-55),(122,-60))
def vag(b):
    """Sony ADPCM, one channel, up to the block that ends it"""
    o=[]; a=c=0
    for p in range(0,len(b)-15,16):
        h=b[p]; s=h&15; f,g=F[min(h>>4,4)]; fl=b[p+1]
        if fl==7: break
        for x in b[p+2:p+16]:
            for v in(x&15,x>>4):
                if v>7: v-=16
                t=((v<<12)>>s)+((a*f+c*g+32)>>6); t=-32768 if t<-32768 else 32767 if t>32767 else t
                c=a; a=t; o.append(t)
        if fl&1: break
    return np.array(o,np.int32)
def disc(head,body):
    """[(rate, samples)] in the order of the numbers the game asks for"""
    ch={head[p:p+8]:p for p in range(0,len(head),16) if head[p:p+4]==b'IECS'}
    def rows(k): v=ch[b'IECS'+k[::-1]]; n=struct.unpack_from('<I',head,v+12)[0]+1; return [v+a for a in struct.unpack_from('<%dI'%n,head,v+16)]
    V,S,T,G=(rows(k) for k in(b'Vagi',b'Smpl',b'Sset',b'Prog')); o=[]
    for g in G:                         # program -> its one split -> set -> sample -> wave
        split=g+struct.unpack_from('<I',head,g)[0]; t=T[struct.unpack_from('<H',head,split)[0]]; m=S[struct.unpack_from('<H',head,t+4)[0]]
        at,rate=struct.unpack_from('<IH',head,V[struct.unpack_from('<H',head,m)[0]]); o.append((rate,vag(body[at:]),(head[m+3+1],head[g+7],head[split+10])))
    return o
ST=[7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767]
IX=[-1,-1,-1,-1,2,4,6,8]; assert len(ST)==89
def step(p,i,v):
    s=ST[i]; d=s>>3
    if v&4: d+=s
    if v&2: d+=s>>1
    if v&1: d+=s>>2
    p+=-d if v&8 else d; return max(-32768,min(32767,p)),max(0,min(88,i+IX[v&7]))
def ima_dec(b):
    o=[]
    for q in range(0,len(b),512):
        p,i=struct.unpack_from('<hB',b,q); o.append(p)
        for x in b[q+4:q+512]:
            for v in(x&15,x>>4): p,i=step(p,i,v); o.append(p)
    return np.array(o,np.int32)
def ima_enc(x):
    x=[int(v) for v in x]; x+=[0]*(-len(x)%1017); o=bytearray(); i=0
    for q in range(0,len(x),1017):
        p=x[q]; o+=struct.pack('<hBB',p,i,0); ns=[]
        for t in x[q+1:q+1017]:
            d=t-p; v=8 if d<0 else 0; d=abs(d); s=ST[i]
            if d>=s: v|=4; d-=s
            if d>=s>>1: v|=2; d-=s>>1
            if d>=s>>2: v|=1
            p,i=step(p,i,v); ns.append(v)
        o+=bytes(ns[k]|ns[k+1]<<4 for k in range(0,1016,2))
    return bytes(o)
def pc_bank(head,body):
    n=head[2]; o=[]
    for k in struct.unpack_from('<%dI'%n,head,8):
        a,ty,rate,fl,block,per,z,count,at,size,z2,z3,vol,pitch,z4=struct.unpack_from('<HHHHHHIIIIIHhHH',head,k); o.append((rate,ima_dec(body[at:at+size])[:count],vol,size))
    return o
VOLUME=-458                                     # hundredths of a decibel; what the PC release has for every officer
def bank(clips):
    """[(rate, samples)] -> header, body as the PC has them"""
    n=len(clips); h=b''; body=b''
    for rate,x in clips:
        x=x[28:]; d=ima_enc(x)                  # the PC's own banks leave out the first, silent block too
        h+=struct.pack('<HHHHHHIIIIIHhHH',0,0x132,rate,0x8800,512,1017,0,len(x),len(body),len(d),0,0,VOLUME,0x1000,0); body+=d
    return struct.pack('<HHI',0x3201,n,len(body))+struct.pack('<%dI'%n,*[8+4*n+40*k for k in range(n)])+h,body
