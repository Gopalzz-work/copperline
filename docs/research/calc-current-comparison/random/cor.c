#include <math.h>
#include <stdio.h>
#include <string.h>
#include "test_calc_copper_drawing.h"
#include <stdlib.h>
#include <time.h>
static CpCopperAnswer a;
static unsigned long long S;static double rnd(double lo,double hi){S^=S<<13;S^=S>>7;S^=S<<17;return lo+(hi-lo)*(double)(S%1000003ull)/1000003.;}
static double px[64],py[64];
static void run(unsigned long long seed,double tg,CpCalcResult*r,CpBoardPoint*at,uint32_t*cells){
 S=seed*2654435761ull+88172645463325252ull;for(int i=0;i<9;i++)rnd(0,1);
 clear_drawing(rnd(0,1)<.4?0:rnd(0,1.5));const double H=8,L=24;const double wn=.05;
 double P[40][2];uint32_t n=0;
 P[n][0]=L;P[n++][1]=0;double x=9;double h=H;
 /* from left top going right */
 double Q[40][2];int q=0;Q[q][0]=0;Q[q++][1]=H;
 int k=3+(int)rnd(0,3.999);
 for(int i=0;i<k;i++){double nh=rnd(0,1)<.35?H-rnd(0,1.5):rnd(1.2,H-1);double w=rnd(0,1)<.4?rnd(.08,.4):rnd(.4,2.);
  Q[q][0]=x;Q[q++][1]=h;Q[q][0]=x;Q[q++][1]=nh;h=nh;x+=w;}
 Q[q][0]=x;Q[q++][1]=h;Q[q][0]=x;Q[q++][1]=H;Q[q][0]=L;Q[q++][1]=H;
 /* polygon: 0,0 ; then L,0; L,H; back */
 n=0;P[n][0]=0;P[n++][1]=0;P[n][0]=L;P[n++][1]=0;for(int i=q-1;i>=0;i--){P[n][0]=Q[i][0];P[n++][1]=Q[i][1];}
 add_shape(polygon(0,P,n));add_pad(box(0,0,0,1,H),0,0);add_pad(box(0,L-1,0,L,H),0,1);
 add_terminal(0);add_terminal(1);
 CpCopperNet net=make_net(1,tg);drawing.sheets[0].thickness=exactly(35e-6);net.window_nm=(int32_t)(1e6*wn+.5);
 cp_copper_solve(&work,&net,&a);*r=a.density;*at=a.density_at;*cells=a.sheet.cells;}
int main(int c,char**v){int from=atoi(v[1]),n=atoi(v[2]);double ft=c>3?atof(v[3]):.01;int out=0,tot=0,ref=0,skip=0,moved=0;double worst=0;
 for(int s=from;s<from+n;s++){CpCalcResult f,r;CpBoardPoint af,ar;uint32_t cf,cc;run((unsigned long long)s,ft,&f,&af,&cf);
  if(f.state!=CP_CALC_CALCULATED){skip++;printf("%d skip %s\n",s,f.subject);continue;}
  const double m=.5*(f.low+f.high);printf("%d fine %.2f..%.2f %u",s,f.low*1e-6,f.high*1e-6,cf);
  double tg[]={.3,.2,.1};for(int i=0;i<3;i++){run((unsigned long long)s,tg[i],&r,&ar,&cc);
   if(r.state!=CP_CALC_CALCULATED){ref++;printf(" | not checked");continue;}
   const double d=hypot(af.x-ar.x,af.y-ar.y)*1e-6;if(d>.2)moved++;
   tot++;const double off=m<r.low?r.low/m-1:m>r.high?1-r.high/m:0;if(off>0)out++;if(off>worst)worst=off;
   printf(" | %.2f..%.2f %s%s%.3f",r.low*1e-6,r.high*1e-6,off>0?"OUT ":"",d>.2?"other ":"",off);}
  puts("");}
 printf("drawings %d, without a fine solution %d; comparisons %d, not checked %d, other place %d, out %d, worst %.3f\n",n,skip,tot,ref,moved,out,worst);}
