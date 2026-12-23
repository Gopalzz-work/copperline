/* A thin straight track between two pads, beside a wide way of the same net. All is exact:
 * the wide way is its squares and 0.5589 for each corner, the density of the track is V / (rho L). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "test_calc_copper_drawing.h"
static CpCopperAnswer a;
static unsigned long long S;static double rnd(double lo,double hi){S^=S<<13;S^=S>>7;S^=S<<17;return lo+(hi-lo)*(double)(S%1000003ull)/1000003.;}
int main(int c,char**v){int from=atoi(v[1]),n=atoi(v[2]),out=0,ref=0,ok=0,badref=0;double worst=0,wide=1;
 for(int s=from;s<from+n;s++){S=(unsigned long long)s*2654435761ull+88172645463325252ull;for(int i=0;i<9;i++)rnd(0,1);
  const double w=exp(rnd(log(.02),log(.3))),L=rnd(.6,3),W=rnd(.4,1),H=rnd(3,12),y=rnd(.2,.8),turn=rnd(0,1)<.4?0:rnd(0,1.5);
  const double es[4]={0,5,10,25};const double e=es[(int)rnd(0,3.999)];double win=exp(rnd(log(.05),log(.5)));if(win>.8*L)win=.8*L;const double ts[3]={.3,.1,.02};const double tg=ts[(int)rnd(0,2.999)];const int cells=rnd(0,1)<.5?0:(int)exp(rnd(log(2000),log(60000)));const int second=rnd(0,1)<.35;
  /* pads: x 0..W and W+L..2W+L, y 0..1; the wide way goes up from y = 1 */
  const double R=2*W+L;clear_drawing(turn);
  add_shape(box(0,0,0,W,H));add_shape(box(0,0,H-W,R,H));add_shape(box(0,R-W,0,R,H));
  add_shape(box((uint8_t)second,W/2,y-w/2,R-W/2,y+w/2));
  if(second){add_shape(box(1,0,0,W,1));add_shape(box(1,R-W,0,R,1));}
  for(int k=0;k<=second;k++){add_pad(box((uint8_t)k,0,0,W,1),(uint8_t)k,0);add_pad(box((uint8_t)k,R-W,0,R,1),(uint8_t)k,1);}
  /* a long uniform track in series, whose density is a random part of that of the thin one */
  const double sq0=2*(H-W-1)/W+L/W+2*.5589,J0=1e-3/(1/sq0+w/L)/(1.7241e-8*L*1e-3)*1e-6;double part=exp(rnd(log(.1),log(3)));double wn=1/(J0*part*.017241);if(wn>1)wn=1;if(wn<2.2*e*1e-3+.03)wn=2.2*e*1e-3+.03;const double Ln=rnd(2,40);
  add_shape(box(0,R-W/2,.5-wn/2,R+Ln+.2,.5+wn/2));add_shape(box(0,R+Ln,0,R+Ln+.5,1));add_pad(box(0,R+Ln,0,R+Ln+.5,1),0,2);
  add_terminal(0);add_terminal(0);add_terminal(1);
  CpCopperNet net=make_net(second?2:1,tg);net.window_nm=(int32_t)lround(win*1e6);net.edge=exactly(e*1e-6);net.max_cells=(uint32_t)cells;
  cp_copper_solve(&work,&net,&a);
  double thin=0,lowest=1e30,highest=0,mid=0;for(int k=-1;k<=1;k++){const double D=k*e*1e-3,w1=w+2*D,W1=W+2*D;if(w1<=0)continue;
   const double sq=(2*(H-W/2-1-W1/2)+R-W-W1)/W1+2*.5589,G=1/sq+w1/L,V=1e-3/G,J=V/(1.7241e-8*L*1e-3)*1e-6;const double Jn=1/((wn+2*D)*.017241);const double JJ=J>Jn?J:Jn;if(k==0){mid=JJ;thin=J;if(V/(1.7241e-8*sq*W*1e-3)*1e-6*2.6*fmax(1,cbrt(.1*W/win))*1.15>JJ)mid=-1;}if(JJ<lowest)lowest=JJ;if(JJ>highest)highest=JJ;}
  if(mid<0)continue;
  const char*st;double lo=a.density.low*1e-6,hi=a.density.high*1e-6,o=0;
  if(a.density.state!=CP_CALC_CALCULATED){st="refused";ref++;if(cells==0&&w>4*e*1e-3+.02)badref++;}
  else{if(highest>hi)o=1-hi/highest;if(lowest<lo&&lo/lowest-1>o)o=lo/lowest-1;st=o>0?"outside":"right";if(o>0)out++;else ok++;if(hi/lo>wide)wide=hi/lo;}
  if(o>worst)worst=o;
  if(c>3||o>0)printf("%d %s Ln %.1f wn %.3f thin/all %.2f {%.3f, %.2f, %.2f, %.1f, %.2f, %.0fe-6, %.2f, %dU, %d, %.2f} cells %u exact %.2f (%.2f..%.2f) got %.2f..%.2f off %.3f %s\n",s,st,Ln,wn,thin/mid,w,L,W,H,win,e,tg,cells,second,turn,a.sheet.cells,mid,lowest,highest,lo,hi,o,a.density.subject?a.density.subject:"");}
 printf("right %d outside %d worst %.3f refused %d (with all squares and a wide enough track %d) widest %.2f\n",ok,out,worst,ref,badref,wide);}
