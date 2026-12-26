/* Decoder for the PS2's IPU still-frame video (MPEG-2 intra macroblocks without headers). Output RGB. */
#include <math.h>
#include <string.h>
#include "tables.h"
typedef struct{const unsigned char*p;int n,pos;}B;
static unsigned show(B*b,int k){unsigned long long v=0;int i,o=b->pos>>3;for(i=0;i<5;i++)v=v<<8|(o+i<b->n?b->p[o+i]:0);return(unsigned)((v>>(40-(b->pos&7)-k))&((1ull<<k)-1));}
static unsigned get(B*b,int k){unsigned v=show(b,k);b->pos+=k;return v;}
static short AC[2][65536];static unsigned char DC[2][1024];static float C[8][8];static int ready;
static const unsigned char ZZ[64]={0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63};
static const unsigned char ALT[64]={0,8,16,24,1,9,2,10,17,25,32,40,48,56,57,49,41,33,26,18,3,11,4,12,19,27,34,42,50,58,35,43,51,59,20,28,5,13,6,14,21,29,36,44,52,60,37,45,53,61,22,30,7,15,23,31,38,46,54,62,39,47,55,63};
static const unsigned char NLQ[32]={0,1,2,3,4,5,6,7,8,10,12,14,16,18,20,22,24,28,32,36,40,44,48,52,56,64,72,80,88,96,104,112};
static void init(void){int t,i,j,k;for(t=0;t<2;t++){const unsigned short*T=t?T15:T14;memset(AC[t],0xff,sizeof AC[t]);
  for(i=0;i<113;i++){int c=T[2*i],n=T[2*i+1];for(j=0;j<1<<(16-n);j++)AC[t][c<<(16-n)|j]=(short)i;}
  const unsigned short*d=t?DCC_C:DCL_C;const unsigned char*b=t?DCC_B:DCL_B;memset(DC[t],0xff,sizeof DC[t]);
  for(i=0;i<12;i++)for(j=0;j<1<<(10-b[i]);j++)DC[t][d[i]<<(10-b[i])|j]=(unsigned char)i;}
 for(k=0;k<8;k++)for(i=0;i<8;i++)C[k][i]=(float)((k?.5:.5/sqrt(2))*cos((2*i+1)*k*3.14159265358979/16));ready=1;}
static int block(B*b,int f,int*dc,int q,short*o,int ch){const unsigned char*sc=f&0x10?ALT:ZZ;int t=!!(f&0x20),i=0,n,sum;const unsigned short*T=t?T15:T14;const unsigned char*db=ch?DCC_B:DCL_B;
 int s=DC[ch][show(b,10)];if(s>11)return-1;b->pos+=db[s];if(s){int v=(int)get(b,s);if(v<1<<(s-1))v-=(1<<s)-1;*dc+=v;}
 memset(o,0,128);o[0]=(short)(*dc<<(3-(f&3)));sum=o[0];
 for(;;){int e=AC[t][show(b,16)],l,r,v;if(e<0)return-2;n=T[2*e+1];b->pos+=n;if(e==112)break;
  if(e==111){r=(int)get(b,6);l=(int)get(b,12);if(l&2048)l-=4096;}else{r=RUN[e];l=LEVEL[e];if(get(b,1))l=-l;}
  i+=r+1;if(i>63)return-3;v=l*q*INTRA[sc[i]]/16;if(v>2047)v=2047;if(v<-2048)v=-2048;o[sc[i]]=(short)v;sum^=v;}
 if(!(sum&1))o[63]^=1;return 0;}
static void idct(const short*c,unsigned char*d,int st){float t[64];int x,y,k;for(y=0;y<8;y++)for(x=0;x<8;x++){float s=0;for(k=0;k<8;k++)s+=c[8*y+k]*C[k][x];t[8*y+x]=s;}
 for(x=0;x<8;x++)for(y=0;y<8;y++){float s=0;for(k=0;k<8;k++)s+=t[8*k+x]*C[k][y];k=(int)floorf(s+.5f);d[y*st+x]=(unsigned char)(k<0?0:k>255?255:k);}}
static unsigned char u8(float v){int k=(int)(v+.5f);return(unsigned char)(k<0?0:k>255?255:k);}
/* returns the number of bytes read, or a negative error; Y, U and V need w*h, w*h/4, w*h/4 bytes (w, h multiples of 16) */
__declspec(dllexport) int ipu_frame(const unsigned char*p,int n,int w,int h,unsigned char*Y,unsigned char*U,unsigned char*V){
 B b={p,n,0};int f,x,y,k,q=1,dc[3];short o[64];if(!ready)init();f=(int)get(&b,8);dc[0]=dc[1]=dc[2]=1<<(7+(f&3));
 for(y=0;y<h;y+=16)for(x=0;x<w;x+=16){int nq=0;if((x||y)&&!get(&b,1))return-10;
  if(!get(&b,1)){if(!get(&b,1))return-11;nq=1;}if(f&4)get(&b,1);if(nq){q=(int)get(&b,5);q=f&0x40?NLQ[q]:2*q;}
  for(k=0;k<6;k++){int r=block(&b,f,dc+(k<4?0:k-3),q,o,k>3);if(r<0)return r;
   if(k<4)idct(o,Y+(y+(k>>1)*8)*w+x+(k&1)*8,w);else idct(o,(k==4?U:V)+y/2*(w/2)+x/2,w/2);}}
 return(b.pos+7)>>3;}
__declspec(dllexport) void ipu_rgb(const unsigned char*Y,const unsigned char*U,const unsigned char*V,int w,int h,unsigned char*o){int x,y;
 for(y=0;y<h;y++)for(x=0;x<w;x++){float cx=(x-.5f)/2,cy=(y-.5f)/2;int W=w/2,H=h/2,x0=(int)floorf(cx),y0=(int)floorf(cy),x1,y1;float a=cx-x0,b=cy-y0,l=1.164f*(Y[y*w+x]-16),u,v;
  x1=x0+1<W?x0+1:W-1;y1=y0+1<H?y0+1:H-1;if(x0<0)x0=0;if(y0<0)y0=0;
#define S(P) ((P[y0*W+x0]*(1-a)+P[y0*W+x1]*a)*(1-b)+(P[y1*W+x0]*(1-a)+P[y1*W+x1]*a)*b-128)
  u=S(U);v=S(V);*o++=u8(l+1.596f*v);*o++=u8(l-.813f*v-.391f*u);*o++=u8(l+2.018f*u);}}
