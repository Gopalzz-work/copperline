#define main main3
#include "slit.c"
#undef main
int main(int c,char**v){const double pi=acos(-1),s1=shape();int bad=0,n=0;
 for(double win=.05;win<.17;win*=2)for(double wn=.15;wn<.4;wn+=.1)for(double W=3;W<5.1;W+=1)for(double d1=.6;d1<1.5;d1+=.2)for(int e=0;e<3;e++)for(int t=0;t<3;t++){
  const double turn=.37*t,D=d1*(1.05+.05*e);double x[2]={8,16+.3*t},d[2]={d1,D};
  solve(W,wn*win,x,d,2,turn,.2,win);const double r=sqrt(2*W*tan(pi*D/2/W))/sqrt(2*pi)*s1/sqrt(win)/W/(1e-3*35e-6)*1e-6,lo=a.density.low*1e-6,hi=a.density.high*1e-6;n++;
  if(r<lo||r>hi){bad++;printf("win %.2f wn %.3f W %.0f d1 %.2f D %.3f turn %.2f ref %.2f got %.2f..%.2f %.3f\n",win,wn*win,W,d1,D,turn,r,lo,hi,1-hi/r);}}
 printf("bad %d of %d\n",bad,n);}
