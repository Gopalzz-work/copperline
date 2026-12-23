#include "common.h"
static void own(uint32_t g,int32_t x,int32_t y,uint32_t l){(void)add_pad(OWN,g,at(x,y),at(600*UM,600*UM),l);}
/* touched pad (like test_passed_pad) and a fourth group on a layer that nothing reaches */
static void touch(bool extra,uint32_t vias){
  board_start(12*MM,12*MM,2U);board.rule.via_size=vias?600*UM:0;
  own(0U,2*MM,2*MM,1U);own(1U,10*MM,2*MM,1U);
  (void)add_pad(OWN,2U,at(6*MM,2400*UM),at(1200*UM,1200*UM),1U);
  (void)add_block(at(5*MM,2600*UM),at(7*MM,4*MM),3U);
  if(extra)own(3U,6*MM,10*MM,2U);
  route_board();char n[60];snprintf(n,60,"touched pad extra=%d vias=%u",extra,vias);show(n);
  printf("   ends connected to the first by the complete copper: %u of %u\n",connected_ends(board.result.partial_track,board.result.partial_via),board.scene.end_count);
}
/* no item at all, a thin area */
static void thin(int32_t h,bool swap){
  board_start(10*MM,10*MM,1U);
  CpBoardPoint q[4]={{5*MM,5*MM},{6*MM,5*MM},{6*MM,5*MM+h},{5*MM,5*MM+h}};
  if(swap)add_end(0U,1U,shape_of(q,4U,0,true));
  CpBoardPoint c=at(2*MM,2*MM);add_end(swap?1U:0U,1U,shape_of(&c,1U,300*UM,false));
  if(!swap)add_end(1U,1U,shape_of(q,4U,0,true));
  route_board();char n[60];snprintf(n,60,"no items, area height %d swap=%d",h,swap);show(n);
}
/* overlapping ends in two groups */
static void over(void){
  board_start(10*MM,10*MM,1U);
  CpBoardPoint q[4]={{5*MM,5*MM},{6*MM,5*MM},{6*MM,6*MM},{5*MM,6*MM}};
  add_end(0U,1U,shape_of(q,4U,0,true));
  CpBoardPoint z[4]={{5500*UM,5500*UM},{8*MM,5500*UM},{8*MM,8*MM},{5500*UM,8*MM}};add_end(1U,1U,shape_of(z,4U,0,true));
  route_board();show("two areas overlap, 2 groups");
}
int main(void){touch(false,0);touch(true,0);touch(true,1);thin(150*UM,false);thin(150*UM,true);thin(220*UM,false);thin(201*UM,false);thin(1000*UM,false);over();return 0;}
