import struct,sys
def ls(p):
    f=open(p,'rb'); f.seek(16*2048); d=f.read(2048); root=d[156:190]
    out=[]
    def walk(lba,sz,pre):
        f.seek(lba*2048); b=f.read(sz); o=0
        while o<sz:
            l=b[o]
            if l==0: o=(o//2048+1)*2048; continue
            L=struct.unpack_from('<I',b,o+2)[0]; S=struct.unpack_from('<I',b,o+10)[0]; fl=b[o+25]; nl=b[o+32]; n=b[o+33:o+33+nl]
            if n not in(b'\0',b'\1'):
                nn=pre+n.decode('latin1').split(';')[0]
                if fl&2: walk(L,S,nn+'/')
                else: out.append((nn,L,S))
            o+=l
    walk(struct.unpack_from('<I',root,2)[0],struct.unpack_from('<I',root,10)[0],'')
    return out
if __name__=='__main__':
    for p in sys.argv[1:]:
        print('##',p); 
        for x in ls(p): print(x)
