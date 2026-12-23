#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "test_calc_copper_drawing.h"
static CpCopperAnswer a;
/* highest mean of r^-1 over r^-1/2 in a unit window: crack along x<0, search of offsets */
static double shape(void){double best=0;const int n=400;for(int i=-6;i<=6;i++){double cx=i/12.;double s1=0,s2=0;for(int k=0;k<n;k++)for(int m=0;m<n;m++){double x=cx-.5+(k+.5)/n,y=-.5+(m+.5)/n,r=hypot(x,y);s2+=1/r;s1+=1/sqrt(r);}if(s2/s1>best)best=s2/s1;}return best;}
static void solve(double W,double wn,const double*x,const double*d,int k,double turn,double tg,double win){
 clear_drawing(turn);double p[40][2];int n=0;const double L=x[k-1]+2.5*W;
#define P(X,Y) (p[n][0]=(X),p[n][1]=(Y),n++)
 P(0,0);P(L,0);P(L,W);for(int i=k-1;i>=0;i--){P(x[i]+wn/2,W);P(x[i]+wn/2,W-d[i]);P(x[i]-wn/2,W-d[i]);P(x[i]-wn/2,W);}P(0,W);
 add_shape(polygon(0,p,(uint32_t)n));add_pad(box(0,0,0,.2,W),0,0);add_pad(box(0,L-.2,0,L,W),0,1);
 add_terminal(0);add_terminal(1);CpCopperNet net=make_net(1,tg);drawing.sheets[0].thickness=exactly(35e-6);net.window_nm=(int32_t)lround(win*1e6);
 cp_copper_solve(&work,&net,&a);}
int main(int c,char**v){const double win=atof(v[1]),wn=atof(v[2]),W=3;const double pi=acos(-1),sh=shape()/sqrt(win);
 printf("shape %.4f\n",sh*sqrt(win));int bad=0,tot=0;
 for(double d1=.6;d1<1.7;d1+=.2)for(double e=.05;e<.5;e+=.1)for(int k=0;k<4;k++)for(int t=0;t<2;t++){double tg=t?.2:.3;double x[3]={7+.137*k,15+.091*k,23};double d[3]={d1,d1+e,d1};
  if(k&1){d[0]=d1+e;d[1]=d1;}
  solve(W,wn,x,d,2,k*.37,tg,win);double kk=sqrt(2*W*tan(pi*(d1+e)/2/W))/sqrt(2*pi)*sh/W;double r=kk/(1e-3*35e-6)*1e-6;double lo=a.density.low*1e-6,hi=a.density.high*1e-6;tot++;
  if(a.density.state!=CP_CALC_CALCULATED||r<lo||r>hi){bad++;printf("d1 %.2f e %.2f k %d tg %.1f ref %.2f got %.2f..%.2f state %d at %.2f %.2f\n",d1,e,k,tg,r,lo,hi,a.density.state,a.density_at.x*1e-6,a.density_at.y*1e-6);}else if(c>3)printf("ok d1 %.2f e %.2f k %d ref %.2f got %.2f..%.2f\n",d1,e,k,r,lo,hi);}
 printf("bad %d of %d\n",bad,tot);}
