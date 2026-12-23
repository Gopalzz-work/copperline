#define main main3
#include "slit.c"
#undef main
static unsigned long long S;static double rnd(double lo,double hi){S^=S<<13;S^=S>>7;S^=S<<17;return lo+(hi-lo)*(double)(S%1000003ull)/1000003.;}
int main(int c,char**v){const int from=atoi(v[1]),n=atoi(v[2]);const double pi=acos(-1),s1=1.9943;int bad=0,refd=0;double worst=0,wide=0;
 for(int s=from;s<from+n;s++){S=(unsigned long long)s*2654435761ull+88172645463325252ull;for(int i=0;i<9;i++)rnd(0,1);
  const double W=rnd(2,8),win=exp(rnd(log(.05),log(.3))),wn=rnd(.1,.4)*win,tg=rnd(0,1)<.5?.3:.2,turn=rnd(0,1)<.3?0:rnd(0,1.5);const int k=2+(int)rnd(0,3.99);
  double x[8],d[8],y=W*2.5;const double top=rnd(.15,.75)*W;double m=0;
  for(int i=0;i<k;i++){x[i]=y+rnd(0,.5);y=x[i]+2*W;d[i]=top*rnd(.75,1);m=fmax(m,d[i]);}
  solve(W,wn,x,d,k,turn,tg,win);const double r=sqrt(2*W*tan(pi*m/2/W))/sqrt(2*pi)*s1/sqrt(win)/W/(1e-3*35e-6)*1e-6,lo=a.density.low*1e-6,hi=a.density.high*1e-6;
  if(a.density.state!=CP_CALC_CALCULATED){refd++;printf("%d refused %d %s\n",s,a.density.reason,a.density.subject);continue;}
  wide=fmax(wide,hi/lo);const double off=r<lo?lo/r-1:r>hi?1-hi/r:0;worst=fmax(worst,off);
  if(off>0){bad++;printf("%d W %.2f win %.3f wn %.3f k %d tg %.1f turn %.2f ref %.2f got %.2f..%.2f off %.3f cells %u\n",s,W,win,wn,k,tg,turn,r,lo,hi,off,a.sheet.cells);}}
 printf("bad %d refused %d of %d worst %.3f widest %.2f\n",bad,refd,n,worst,wide);}
