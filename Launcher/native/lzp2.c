/* LZP2 codec (Koei). Format notes: DW6 Overhaul docs/formats/linkdata.md
   build: gcc -O2 -shared -static -o lzp2.dll lzp2.c */
#include <string.h>
#include <stdlib.h>
#define API __declspec(dllexport)
API int lz_dec(const unsigned char*s,int n,unsigned char*o,int cap){
  int p=0,q=0;
  while(p<n){ int c=s[p++]; if(!c) return q;
    if(c<0x40){ if(p+c>n||q+c>cap) return -1; memcpy(o+q,s+p,c); p+=c;q+=c; }
    else if(c<0x80){ if(p+2>n) return -1; int k=((c&63)<<8|s[p])+4,v=s[p+1]; p+=2; if(q+k>cap) return -1; memset(o+q,v,k); q+=k; }
    else { if(p>=n) return -1; int L=((c>>3)&15)+3,D=((c&7)<<8|s[p++])+1; if(D>q||q+L>cap) return -1; while(L--){o[q]=o[q-D];q++;} } }
  return -1; }
#define HS 65536
API int lz_enc(const unsigned char*s,int n,unsigned char*o,int cap){
  int*head=malloc(HS*sizeof(int)),*prev=malloc(2048*sizeof(int)); int i,q=0,p=0,lit=0;
  for(i=0;i<HS;i++)head[i]=-1; for(i=0;i<2048;i++)prev[i]=-1;
#define H(x) (((s[x]*2654435761u)^(s[(x)+1]*40503u)^(s[(x)+2]*7919u))&(HS-1))
#define INS(x) do{ if((x)+2<n){int h=H(x);prev[(x)&2047]=head[h];head[h]=(x);} }while(0)
#define FLUSH() do{ int a=lit; while(a<p){int k=p-a>63?63:p-a; if(q+k+1>cap){q=-1;goto done;} o[q++]=k; memcpy(o+q,s+a,k); q+=k;a+=k;} }while(0)
  while(p<n){
    int run=1; while(p+run<n&&run<0x3fff+4&&s[p+run]==s[p])run++;
    int bl=0,bd=0;
    if(run<19&&p+2<n){ int c=head[H(p)],t=64; while(c>=0&&p-c<=2048&&t--){ int l=0; while(l<18&&p+l<n&&s[c+l]==s[p+l])l++; if(l>bl){bl=l;bd=p-c;if(l==18)break;} int nx=prev[c&2047]; if(nx>=c)break; c=nx; } }
    if(run>=4&&run>=bl){ FLUSH(); if(q+3>cap){q=-1;goto done;} int k=run-4; o[q++]=0x40|k>>8;o[q++]=k&255;o[q++]=s[p]; int e=p+run; int a=run>40?e-20:p; for(;a<e;a++)INS(a); p=e; lit=p; }
    else if(bl>=3){ FLUSH(); if(q+2>cap){q=-1;goto done;} o[q++]=0x80|(bl-3)<<3|(bd-1)>>8;o[q++]=(bd-1)&255; int e=p+bl; for(;p<e;p++)INS(p); lit=p; }
    else { INS(p); p++; } }
  FLUSH(); if(q+1>cap){q=-1;goto done;} o[q++]=0;
done: free(head);free(prev); return q; }

/* The same format, packed as small as it goes: every way to write the rest is weighed, from the end. */
API int lz_best(const unsigned char*s,int n,unsigned char*o,int cap){
  int*head=malloc(HS*sizeof(int)),*prev=malloc(2048*sizeof(int)),*A=malloc((n+1)*sizeof(int)),*L=malloc((n+1)*sizeof(int));
  unsigned char*bl=malloc(n+1); unsigned short*bd=malloc(2*(n+1)),*how=malloc(2*(n+1)); int i,q=0,p=0,run=0;
  for(i=0;i<HS;i++)head[i]=-1; for(i=0;i<2048;i++)prev[i]=-1;
  for(i=0;i<n;i++){ int b=0,d=0; if(i+2<n){ int c=head[H(i)]; while(c>=0&&i-c<=2048){ int l=0; while(l<18&&i+l<n&&s[c+l]==s[i+l])l++; if(l>b){b=l;d=i-c;if(l==18)break;} int nx=prev[c&2047]; if(nx>=c)break; c=nx; } } bl[i]=b; bd[i]=d; INS(i); }
  A[n]=L[n]=0; /* cost in 1/64 of a byte; L: a stretch of single bytes is already open */
  for(i=n-1;i>=0;i--){ int k,best=64+65+L[i+1],w=0; run=(i+1<n&&s[i+1]==s[i])?(run<0x3fff+4?run+1:run):1;
    for(k=3;k<=bl[i];k++) if(128+A[i+k]<best){best=128+A[i+k];w=k;}
    if(run>=4){ if(192+A[i+run]<best){best=192+A[i+run];w=0x8000;} }
    A[i]=best; how[i]=w; L[i]=65+L[i+1]<A[i]?65+L[i+1]:A[i]; }
  while(p<n){ int w=how[p];
    if(w==0x8000){ int k=1; while(p+k<n&&k<0x3fff+4&&s[p+k]==s[p])k++; if(q+3>cap){q=-1;goto done;} o[q++]=0x40|(k-4)>>8;o[q++]=(k-4)&255;o[q++]=s[p]; p+=k; }
    else if(w){ if(q+2>cap){q=-1;goto done;} o[q++]=0x80|(w-3)<<3|(bd[p]-1)>>8;o[q++]=(bd[p]-1)&255; p+=w; }
    else { int a=p++; while(p<n&&p-a<63&&65+L[p+1]<A[p])p++; if(q+p-a+1>cap){q=-1;goto done;} o[q++]=p-a; memcpy(o+q,s+a,p-a); q+=p-a; } }
  if(q+1>cap){q=-1;goto done;} o[q++]=0;
done: free(head);free(prev);free(A);free(L);free(bl);free(bd);free(how); return q; }
