/* Two equal holes on both sides of the axis of a mirror drawing: each one has half of the current. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "test_calc_copper_drawing.h"
static CpCopperAnswer a;
static unsigned long long S;static double rnd(double lo,double hi){S^=S<<13;S^=S>>7;S^=S<<17;return lo+(hi-lo)*(double)(S%1000003ull)/1000003.;}
int main(int c,char**v){int from=atoi(v[1]),n=atoi(v[2]),out=0,ref=0,ok=0;double worst=0,wide=0;(void)c;
 for(int s=from;s<from+n;s++){S=(unsigned long long)s*2654435761ull+88172645463325252ull;for(int i=0;i<9;i++)rnd(0,1);
  const double W=rnd(2,6),L=rnd(8,20),half=rnd(.2,W/2-.3),turn=rnd(0,1)<.4?0:rnd(0,1.5),x=rnd(3,L-3);const double ds[3]={.2,.3,.5};const double d=ds[(int)rnd(0,2.999)];const double ts[3]={.02,.1,.2};const double tg=ts[(int)rnd(0,2.999)];const double off=rnd(0,.7);const double pl=rnd(0,1)<.5?25e-6:10e-6;const double e=rnd(0,1)<.5?0:10e-6;
  clear_drawing(turn);add_shape(box(0,0,off,x+.6,off+W));add_shape(box(1,x-.6,off,L,off+W));
  add_hole(x,off+W/2-half,d,1,exactly(pl));add_hole(x,off+W/2+half,d,1,exactly(pl));
  add_pad(box(0,.1,off+.1,.6,off+W-.1),0,0);add_pad(box(1,L-.6,off+.1,L-.1,off+W-.1),1,1);add_terminal(0);add_terminal(4);
  CpCopperNet net=make_net(2,tg);for(int i=0;i<2;i++)drawing.sheets[i].thickness=exactly(35e-6);net.edge=exactly(e);net.window_nm=200000;
  cp_copper_solve(&work,&net,&a);
  if(a.hole_current.state!=CP_CALC_CALCULATED){ref++;printf("%d refused %s\n",s,a.hole_current.subject);continue;}
  const double lo=a.hole_current.low/4,hi=a.hole_current.high/4;const double o=.5<lo?lo/.5-1:.5>hi?1-hi/.5:0;if(o>0){out++;printf("%d W %.2f L %.1f half %.2f d %.1f tg %.2f turn %.2f e %.0f: %.4f..%.4f off %.4f power %.4f..%.4f rounds %u cells %u\n",s,W,L,half,d,tg,turn,e*1e6,lo,hi,o,a.power.low,a.power.high,a.sheet.rounds,a.sheet.cells);}else ok++;if(o>worst)worst=o;if(hi-lo>wide)wide=hi-lo;}
 printf("drawings %d right %d outside %d refused %d worst %.4f widest %.4f\n",n,ok,out,ref,worst,wide);}
