import struct,sys,collections,re
import os
G=os.environ['DW5_GAME'].replace('\\','/')+'/'
def idx(p):
    b=open(p,'rb').read(); m,n,tot,z=struct.unpack_from('<4sIII',b)
    return [struct.unpack_from('<IIII',b,16+16*i) for i in range(n)],m,tot
if __name__=='__main__':
    for nm in ('LINKDATA','LINKBGM','JP/LINKSE','US/LINKSE','JP/LINKVOI','US/LINKVOI'):
        e,m,t=idx(G+'linkdata/'+nm+'.IDX'); print(nm,m,len(e),hex(t),'nonzero',sum(1 for x in e if x[2]))
    e,_,_=idx(G+'linkdata/LINKDATA.IDX'); f=open(G+'linkdata/LINKDATA.BIN','rb')
    rows=[]
    asc=re.compile(rb"[A-Za-z][A-Za-z ,.'!?\-]{11,}"); 
    for i,(s,c,sz,z) in enumerate(e):
        f.seek(s*2048); b=f.read(sz)
        eng=sum(len(x) for x in asc.findall(b) if b' ' in x)
        # sjis hiragana/katakana density
        kana=len(re.findall(rb'(?:\x82[\x9f-\xf1]){2,}',b))
        rows.append((i,sz,b[:16].hex(),re.sub(rb'[^ -~]',b'.',b[:8]).decode(),eng,kana))
    open('entries.tsv','w').write('\n'.join('\t'.join(map(str,r)) for r in rows))
    print(collections.Counter(r[3][:4] for r in rows).most_common(25))
    print('ENG'); [print(r) for r in sorted(rows,key=lambda r:-r[4])[:25]]
    print('KANA'); [print(r) for r in sorted(rows,key=lambda r:-r[5])[:40]]
