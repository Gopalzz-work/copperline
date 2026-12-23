#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "test_calc_copper_drawing.h"
static CpCopperAnswer a;
/* track of width 1 with a square bend, then a long taper to a straight neck of width n */
static double solve(double n,double turn,double tg,double win,double sx,double sy){
 clear_drawing(0);
 drawing.turn=turn;
 const double L=8+sx,H=14+sy,c=L-.5;
 const double p[][2]={{0,0},{L,0},{L,3},{c+n/2,7},{c+n/2,9},{L,13},{L,H},{L-1,H},{L-1,13},{c-n/2,9},{c-n/2,7},{L-1,3},{L-1,1},{0,1}};
 add_shape(polygon(0,p,14));add_pad(box(0,0,0,.2,1),0,0);add_pad(box(0,L-1,H-.2,L,H),0,1);
 add_terminal(0);add_terminal(1);CpCopperNet net=make_net(1,tg);drawing.sheets[0].thickness=exactly(35e-6);net.window_nm=(int32_t)lround(win*1e6);
 cp_copper_solve(&work,&net,&a);return 0;}
int main(int c,char**v){double win=c>1?atof(v[1]):.1,F=win<.2?2.596:1.807;
 for(double n=.3;n<.72;n+=.02)for(int t=0;t<3;t++)for(int k=0;k<4;k++){double tg=t==0?.3:t==1?.2:.1,turn=k*.37;
  solve(n,turn,tg,win,.137*k,.071*k);double r=fmax(F,1/n)/(1e-3*35e-6)*1e-6;double lo=a.density.low*1e-6,hi=a.density.high*1e-6;
  if(a.density.state!=CP_CALC_CALCULATED||r<lo||r>hi)printf("n %.2f tg %.1f turn %.2f ref %.2f got %.2f..%.2f state %d %s\n",n,tg,turn,r,lo,hi,a.density.state,F>1/n?"bend":"neck");}
 puts("end");}
