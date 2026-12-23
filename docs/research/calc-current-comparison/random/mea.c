#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "test_calc_copper_drawing.h"
static CpCopperAnswer a;
static unsigned long long S;static double rnd(double lo,double hi){S^=S<<13;S^=S>>7;S^=S<<17;return lo+(hi-lo)*(double)(S%1000003ull)/1000003.;}
int main(int c,char**v){int from=atoi(v[1]),n=atoi(v[2]);int out=0,tot=0,ref=0;double worst=0,tmax=0,wide=0;(void)c;
 for(int s=from;s<from+n;s++)for(int k=0;k<2;k++){S=(unsigned long long)s*2654435761ull+88172645463325252ull;for(int i=0;i<9;i++)rnd(0,1);
  double tg=k?.05:.2;clear_drawing(rnd(0,1)<.4?0:rnd(0,1.5));int arms=2+(int)rnd(0,3.999);double w=rnd(.3,3),g=w*rnd(.08,1.5),L=w*rnd(6,20);
  double p=w+g;for(int i=0;i<arms;i++){add_shape(box(0,0,i*p,L,i*p+w));if(i+1<arms){double x=i%2?0:L-w;add_shape(box(0,x,i*p,x+w,(i+1)*p+w));}}
  add_pad(box(0,0,0,w,w),0,0);int e=arms-1;double x=e%2?0:L-w;add_pad(box(0,x,e*p,x+w,e*p+w),0,1);add_terminal(0);add_terminal(1);
  double sq=2*(L/w-2)+(arms-2)*(L/w-2)+(arms-1)*(2*.5589+g/w);
  CpCopperNet net=make_net(1,tg);net.window_nm=(int32_t)(w*2e5);clock_t t=clock();cp_copper_solve(&work,&net,&a);double sec=(double)(clock()-t)/CLOCKS_PER_SEC;if(sec>tmax)tmax=sec;tot++;
  if(a.drop[1].state!=CP_CALC_CALCULATED){ref++;printf("%d not checked %s\n",s,a.drop[1].subject);continue;}
  double lo=a.drop[1].low*1e3/sq,hi=a.drop[1].high*1e3/sq;double off=lo>1?lo-1:hi<1?1-hi:0;if(off>.003)out++;if(off>worst)worst=off;if(hi/lo>wide)wide=hi/lo;
  printf("%d arms %d w %.2f gap %.2f L %.1f turn %.2f tg %.2f: exact %.1f squares, %.3f..%.3f density %d %.1fs %u %s\n",s,arms,w,g,L,drawing.turn,tg,sq,lo,hi,a.density.state,sec,a.sheet.cells,off>.003?"OUT":"");}
 printf("solutions %d, not checked %d, out %d, worst %.4f, widest range %.2f, longest %.1f s\n",tot,ref,out,worst,wide,tmax);}
