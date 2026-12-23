#include "common.h"
/* The long row of test_long_row, on more layers. pads: number of own pads in the group */
static void row(int32_t pads, uint32_t layers, uint32_t padlayers, uint32_t rulelayers, int32_t closedfrom){
  const int32_t PITCH=510*UM;
  board_start(100*MM,20*MM,layers);
  board.rule.width=150*UM; board.rule.min_width=150*UM; board.rule.clearance=125*UM; board.rule.via_size=0;
  board.rule.layers=rulelayers;
  const int32_t left=5*MM+12345; const int32_t open=left+(pads/2+((pads/2)%2==0?1:0))*PITCH;
  uint32_t own_count=0;
  for(int32_t i=0;i<pads;++i){ const int32_t x=left+i*PITCH; const bool own=i%2==1;
    (void)add_pad(own?OWN:OTHER,0U,at(x,5*MM+77),at((own?200:620)*UM,2*MM),padlayers); own_count+=own;
    if(own&&x!=open)(void)add_block(at(x-50*UM,6300*UM),at(x+50*UM,6500*UM),padlayers);
  }
  (void)closedfrom;
  (void)add_block(at(0,2*MM),at(100*MM,3*MM),(1U<<layers)-1U);
  for(uint32_t i=0;i<board.scene.item_count;++i)board.items[i].clearance=125*UM;
  (void)add_pad(OWN,1U,at(open-2*PITCH,8*MM),at(400*UM,400*UM),padlayers);
  route_board(); char n[80]; snprintf(n,80,"row own=%u layers=%u pad=%x rule=%x",own_count,layers,padlayers,rulelayers); show(n);
}
int main(void){
  row(65,1,1,1,0); row(65,2,1,3,0); row(65,4,1,15,0); row(65,4,15,15,0); row(33,4,15,15,0);row(41,4,1,15,0);
  row(129,4,1,15,0); row(129,2,1,3,0); row(129,1,1,1,0);
  return 0;}
