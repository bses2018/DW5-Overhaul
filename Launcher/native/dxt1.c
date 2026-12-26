/* DXT1 for opaque video frames: end points along the main axis of the colours, then two rounds of least squares. */
#include <math.h>
#include <string.h>
static int q565(const float*c){int r=(int)(c[0]*31/255+.5f),g=(int)(c[1]*63/255+.5f),b=(int)(c[2]*31/255+.5f);
#define K(v,m) v=v<0?0:v>m?m:v
 K(r,31);K(g,63);K(b,31);return r<<11|g<<5|b;}
static void ex(int c,float*o){int r=c>>11,g=c>>5&63,b=c&31;o[0]=(float)(r<<3|r>>2);o[1]=(float)(g<<2|g>>4);o[2]=(float)(b<<3|b>>2);}
static float fit(const float p[16][3],int*c0,int*c1,unsigned*ix){float P[4][3],e=0;int i,j,k;if(*c0<*c1){i=*c0;*c0=*c1;*c1=i;}ex(*c0,P[0]);ex(*c1,P[1]);
 for(k=0;k<3;k++){P[2][k]=(2*P[0][k]+P[1][k])/3;P[3][k]=(P[0][k]+2*P[1][k])/3;}*ix=0;
 for(i=0;i<16;i++){float b=1e30f;int n=0;for(j=0;j<(*c0==*c1?1:4);j++){float d=0;for(k=0;k<3;k++){float t=p[i][k]-P[j][k];d+=t*t;}if(d<b)b=d,n=j;}e+=b;*ix|=(unsigned)n<<2*i;}return e;}
__declspec(dllexport) void dxt1(const unsigned char*rgb,int w,int h,unsigned char*o){int x,y,i,j,k,r;static const float W[4]={1,0,2/3.f,1/3.f};
 for(y=0;y<h;y+=4)for(x=0;x<w;x+=4,o+=8){float p[16][3],m[3]={0},C[3][3]={{0}},v[3]={1,1,1},A[3],Z[3],lo=1e30f,hi=-1e30f;int c0,c1,b0,b1;unsigned ix,bi;float e,be;
  for(i=0;i<16;i++)for(k=0;k<3;k++){p[i][k]=rgb[((y+i/4)*w+x+i%4)*3+k];m[k]+=p[i][k]/16;}
  for(i=0;i<16;i++)for(j=0;j<3;j++)for(k=0;k<3;k++)C[j][k]+=(p[i][j]-m[j])*(p[i][k]-m[k]);
  for(r=0;r<8;r++){float t[3],n=0;for(j=0;j<3;j++){t[j]=0;for(k=0;k<3;k++)t[j]+=C[j][k]*v[k];n+=t[j]*t[j];}if(n<1e-9f)break;n=1/sqrtf(n);for(j=0;j<3;j++)v[j]=t[j]*n;}
  {float n=0;for(k=0;k<3;k++)n+=v[k]*v[k];n=1/sqrtf(n);for(k=0;k<3;k++)v[k]*=n;}
  for(i=0;i<16;i++){float t=0;for(k=0;k<3;k++)t+=(p[i][k]-m[k])*v[k];if(t<lo)lo=t;if(t>hi)hi=t;}
  for(k=0;k<3;k++){A[k]=m[k]+v[k]*hi;Z[k]=m[k]+v[k]*lo;}
  c0=q565(A);c1=q565(Z);be=fit(p,&c0,&c1,&bi);b0=c0;b1=c1;
  for(r=0;r<2;r++){float aa=0,ab=0,bb=0,ax[3]={0},bx[3]={0},d;for(i=0;i<16;i++){float a=W[bi>>2*i&3],b=1-a;aa+=a*a;ab+=a*b;bb+=b*b;for(k=0;k<3;k++){ax[k]+=a*p[i][k];bx[k]+=b*p[i][k];}}
   d=aa*bb-ab*ab;if(fabsf(d)<1e-6f)break;for(k=0;k<3;k++){A[k]=(bb*ax[k]-ab*bx[k])/d;Z[k]=(aa*bx[k]-ab*ax[k])/d;}
   c0=q565(A);c1=q565(Z);e=fit(p,&c0,&c1,&ix);if(e<be){be=e;b0=c0;b1=c1;bi=ix;}else break;}
  o[0]=(unsigned char)b0;o[1]=(unsigned char)(b0>>8);o[2]=(unsigned char)b1;o[3]=(unsigned char)(b1>>8);memcpy(o+4,&bi,4);}}
