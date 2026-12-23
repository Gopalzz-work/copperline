#include <math.h>
#include <stdio.h>
#include <string.h>
#include "test_calc_copper_drawing.h"
#include <stdlib.h>
#include <time.h>
static CpCopperAnswer a;
static unsigned long long S;static double rnd(double lo,double hi){S^=S<<13;S^=S>>7;S^=S<<17;return lo+(hi-lo)*(double)(S%1000003ull)/1000003.;}
static int run(unsigned long long seed,double tg,CpCalcResult*r,double*secs,uint32_t*cells){
 S=seed*2654435761ull+88172645463325252ull;for(int i=0;i<9;i++)rnd(0,1);
 clear_drawing(rnd(0,1)<.4?0:rnd(0,1.5));double L=rnd(8,80);double ws[]={.1,.2,.3,.5,1};const double wn=ws[(int)rnd(0,4.999)];
 double x=0,y=0;int n=2+(int)rnd(0,4);double w0=rnd(.3,L/3),pa=rnd(.3,.9),pb=rnd(.3,.9);
 add_shape(box(0,0,0,w0,w0));add_pad(box(0,0,0,w0*pa,w0*pb),0,0);
 double lw=w0;
 for(int i=0;i<n;i++){double w=rnd(0,1)<.3?rnd(.15,.6):rnd(.5,L/3),len=w+rnd(0,1)*(rnd(0,1)<.4?1.:L/2)+1.25*wn;
  if(i%2==0){add_shape(box(0,x,y,x+len+w,y+w));x+=len;}else{add_shape(box(0,x,y,x+w,y+len+w));y+=len;}lw=w;}
 add_shape(box(0,x,y,x+lw+1,y+lw+1));add_pad(box(0,x+lw*.5,y+lw*.5,x+lw+1,y+lw+1),0,1);
 add_terminal(0);add_terminal(1);
 CpCopperNet net=make_net(1,tg);drawing.sheets[0].thickness=exactly(35e-6);net.window_nm=(int32_t)(1e6*wn+.5);
 clock_t t=clock();cp_copper_solve(&work,&net,&a);*secs=(double)(clock()-t)/CLOCKS_PER_SEC;*r=a.density;*cells=a.sheet.cells;if(tg<.01)printf("%llu W%.1f ",seed,wn);return (int)a.sheet.status;}
int main(int c,char**v){int from=atoi(v[1]),n=atoi(v[2]);int out=0,tot=0,refused=0,skipped=0;double worst=0;(void)c;
 for(int s=from;s<from+n;s++){CpCalcResult f,r;double t0;uint32_t c0;(void)run((unsigned long long)s,.004,&f,&t0,&c0);
  if(f.state!=CP_CALC_CALCULATED){skipped++;printf("skip: %s\n",f.subject);continue;}
  const double m=.5*(f.low+f.high);printf("fine %.2f..%.2f",f.low*1e-6,f.high*1e-6);
  double tg[]={.2,.04};for(int i=0;i<2;i++){double t;uint32_t cc;(void)run((unsigned long long)s,tg[i],&r,&t,&cc);
   if(r.state!=CP_CALC_CALCULATED){refused++;printf(" | tg%.2f not checked: %s",tg[i],r.subject);continue;}
   tot++;const double off=m<r.low?r.low/m-1:m>r.high?1-r.high/m:0;if(off>0)out++;if(off>worst)worst=off;
   printf(" | tg%.2f %.2f..%.2f %s%.3f",tg[i],r.low*1e-6,r.high*1e-6,off>0?"OUT ":"",off);}
  puts("");}
 printf("drawings %d, without a fine solution %d; comparisons %d, not checked %d, out %d, worst %.3f\n",n,skipped,tot,refused,out,worst);}
