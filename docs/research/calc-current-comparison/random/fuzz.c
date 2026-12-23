#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include "test_calc_copper_drawing.h"
#include "../src/calc_heat.h"
static CpCopperAnswer a[3]; static CpHeatAnswer h[3]; static CpCopperRange src[4]; static CpHeatSheet hs[4];
static uint64_t rs; static double rnd(void){rs^=rs<<13;rs^=rs>>7;rs^=rs<<17;return (double)(rs>>11)/9007199254740992.0;}
static double in(double lo,double hi){return lo+(hi-lo)*rnd();}
static CpCopperShape trk(uint8_t l,double x1,double y1,double x2,double y2,double w){CpCopperShape s={CP_COPPER_TRACK,l,place(x1,y1),place(x2,y2),(int32_t)lround(w*1e6),0,0};return s;}
static bool meet(const CpCalcResult*x,const CpCalcResult*y){double t=1e-9*fabs(x->high)+1e-15;return x->low<=y->high+t&&y->low<=x->high+t;}
static void draw(uint64_t seed,double turn,uint32_t layers,bool board){rs=seed*0x9E3779B97F4A7C15ULL+1;for(int i=0;i<20;i++)rnd();clear_drawing(turn);
  if(board)add_shape(box((uint8_t)CP_COPPER_BOARD_LAYER,-1,-1,31,21));
  for(uint32_t l=0;l<layers;l++){int n=2+(int)(rnd()*4);for(int i=0;i<n;i++){double k=rnd();double x=in(0,25),y=in(0,16);
    if(k<.4)add_shape(box((uint8_t)l,x,y,x+in(.5,12),y+in(.5,8)));else if(k<.8)add_shape(trk((uint8_t)l,x,y,in(0,30),in(0,20),in(.1,3)));else add_shape(disc((uint8_t)l,x,y,in(.5,8)));}
    add_shape(trk((uint8_t)l,1,1+18*rnd(),29,1+18*rnd(),in(.3,2)));add_shape(trk((uint8_t)l,1,1,1,19,in(.3,1)));}
  int nh=1+(int)(rnd()*6);
  CpCopperContact save[8];int ns=0;
  for(int i=0;i<nh;i++){double x=i==0?1:in(1,29),y=i==0?10:in(1,19);add_hole(x,y,in(.2,1.2),(uint8_t)(layers-1),exactly(25e-6));}
  (void)save;(void)ns;
  if(layers<2)drawing.contact_count=0;
  add_pad(box(0,.6,.6,1.4,2),0,0);add_pad(disc(0,28.5,in(1,19),1.0),0,1);
  double yy=in(2,18);add_pad(disc(0,1,yy,.6),0,2);
}
int main(int argc,char**argv){(void)argc;uint64_t s0=strtoull(argv[1],0,10);double limit=atof(argv[2]);clock_t t0=clock();unsigned n=0,solved=0,open=0,unb=0,other=0,bad=0;double worst=0;
 for(uint64_t s=s0;(double)(clock()-t0)/CLOCKS_PER_SEC<limit;s+=1000){n++;uint32_t layers=1+(uint32_t)(s/1000%4);bool board=(s/1000/4)%2==1&&layers>1;
  for(int v=0;v<3;v++){double target=v==0?.8:v==1?.15:.25;double turn=v==2?.5:0;draw(s,turn,layers,board);
   clock_t t1=clock();
   if(!board){add_terminal(0);add_terminal(1.0);add_terminal(.5);CpCopperNet net=make_net(layers,target);net.window_nm=200000;if(v!=2||1){net.temperature=range(20,30);}cp_copper_solve(&work,&net,&a[v]);}
   else{CpHeatBoard b={0};for(int i=0;i<4;i++){hs[i].thickness=exactly(35e-6);hs[i].insulation=range(.4e-3,.5e-3);}
    b.drawing.shapes=drawing.shapes;b.drawing.shape_count=drawing.shape_count;b.drawing.points=drawing.points;b.drawing.point_count=drawing.point_count;b.sheets=hs;b.sheet_count=layers;b.contacts=drawing.contacts;b.contact_count=drawing.contact_count;
    src[0]=exactly(.1);src[1]=range(.04,.05);src[2]=exactly(0);b.sources=src;b.source_count=3;b.copper=exactly(390);b.along=exactly(.8);b.through=exactly(.3);b.top=range(9,10);b.bottom=exactly(8);b.ambient=exactly(25);b.edge=exactly(0);b.target=target;cp_heat_solve(&work,&b,&h[v]);}
   double dt=(double)(clock()-t1)/CLOCKS_PER_SEC;if(dt>worst){worst=dt;}
  }
  CpSheetStatus st[3];for(int v=0;v<3;v++)st[v]=board?h[v].sheet.status:a[v].sheet.status;
  if(st[0]!=st[1]||st[0]!=st[2]){printf("seed %llu layers %u board %d status %d %d %d\n",(unsigned long long)s,layers,board,st[0],st[1],st[2]);bad++;continue;}
  if(st[0]==CP_SHEET_OPEN){open++;continue;} if(st[0]==CP_SHEET_UNBOUNDED){unb++;continue;} if(st[0]!=CP_SHEET_SOLVED){other++;printf("seed %llu layers %u board %d status %d\n",(unsigned long long)s,layers,board,st[0]);continue;}
  solved++;
  for(int i=0;i<3;i++)for(int v=1;v<3;v++){const CpCalcResult*x=board?&h[0].source[i]:&a[0].drop[i],*y=board?&h[v].source[i]:&a[v].drop[i],*z=board?&h[1].source[i]:&a[1].drop[i];
    if(x->state!=CP_CALC_CALCULATED||y->state!=CP_CALC_CALCULATED||!meet(x,y)||!meet(z,y)){bad++;printf("seed %llu layers %u board %d terminal %d: %g..%g / %g..%g / %g..%g\n",(unsigned long long)s,layers,board,i,x->low,x->high,z->low,z->high,y->low,y->high);}}
  if(!board&&(!meet(&a[0].power,&a[1].power)||!meet(&a[2].power,&a[1].power))){bad++;printf("seed %llu power\n",(unsigned long long)s);}
  if(!board&&!meet(&a[2].density,&a[1].density)){printf("seed %llu density %g..%g / %g..%g\n",(unsigned long long)s,a[1].density.low,a[1].density.high,a[2].density.low,a[2].density.high);}
 }
 printf("%u drawings: solved %u open %u unbounded %u other %u bad %u, slowest %.2f s\n",n,solved,open,unb,other,bad,worst);return bad!=0;}
