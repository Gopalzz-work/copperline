#include "common.h"
/* An oblong pad 1.4 x 0.41 mm, given as an area: the inner rectangle and its radius (geom.h: "round corners: the inner 4 points, filled"). No other item. */
static void pad(int32_t h,int32_t rad,bool turn){
  board_start(20*MM,20*MM,1U);
  const int32_t x=12*MM+12345,y=10*MM+6789;
  CpBoardPoint q[4]={{x,y},{x+MM,y},{x+MM,y+h},{x,y+h}};if(turn){CpBoardPoint t[4]={q[2],q[3],q[0],q[1]};memcpy(q,t,sizeof q);}
  add_end(0U,1U,shape_of(q,4U,rad,true));CpBoardPoint c=at(3*MM,3*MM);add_end(1U,1U,shape_of(&c,1U,300*UM,false));
  route_board();char n[80];snprintf(n,80,"oblong pad inner %d um radius %d um turn=%d",h/UM,rad/UM,turn);show(n);}
static void outside(int32_t x){board_start(10*MM,10*MM,1U);CpBoardPoint a=at(x,5*MM),b=at(5*MM,5*MM);add_end(0U,1U,shape_of(&a,1U,300*UM,false));add_end(1U,1U,shape_of(&b,1U,300*UM,false));route_board();char n[80];snprintf(n,80,"pad at x=%d um, region to 10000",x/UM);show(n);}
int main(void){pad(10*UM,200*UM,false);pad(10*UM,200*UM,true);pad(0,200*UM,false);pad(0,200*UM,true);pad(20*UM,200*UM,true);pad(20*UM,400*UM,true);pad(200*UM,200*UM,true);outside(9900*UM);outside(10100*UM);outside(12*MM);outside(30*MM);return 0;}
