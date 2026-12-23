#include "common.h"
static void zone(uint32_t g,int32_t x0,int32_t y0,int32_t x1,int32_t y1){CpBoardPoint q[4]={{x0,y0},{x1,y0},{x1,y1},{x0,y1}};add_end(g,1U,shape_of(q,4U,0,true));}
static void s(int32_t side,bool goalpad){
  board_start(100*MM,100*MM,1U);
  zone(0U,MM,MM,MM+side,MM+side);
  if(goalpad){for(int i=0;i<3;++i)zone(1U,MM+i*2*MM,MM+side+MM,2*MM+i*2*MM,MM+side+2*MM);}
  else zone(1U,MM,MM+side+MM,MM+side,MM+2*side+MM);
  route_board();char n[70];snprintf(n,70,"zones %d mm, gap 1 mm",side/MM);show(n);
}
int main(void){s(10*MM,false);s(20*MM,false);s(25*MM,false);s(30*MM,false);s(40*MM,false);s(30*MM,true);s(45*MM,true);return 0;}
