#include "common.h"
/* A: end is an existing track on layer 1 only; rule.layers = layer 0 only; via allowed. */
static void a(int32_t off){
  board_start(20*MM,20*MM,2U);
  board.rule.layers=1U;
  (void)add_pad(OWN,0U,at(5*MM,10*MM),at(MM,MM),1U);
  (void)add_track(OWN,1U,at(12*MM+off,5*MM),at(12*MM+off,15*MM),1U);
  route_board(); char n[64]; snprintf(n,64,"A track on closed layer off=%d",off); show(n);
}
/* A2: same but track vertical, layer 1, all layers permitted = control */
static void a2(int32_t off){
  board_start(20*MM,20*MM,2U);
  (void)add_pad(OWN,0U,at(5*MM,10*MM),at(MM,MM),1U);
  (void)add_track(OWN,1U,at(12*MM+off,5*MM),at(12*MM+off,15*MM),1U);
  route_board(); char n[64]; snprintf(n,64,"A2 control off=%d",off); show(n);
}
/* B: no_tracks area (vias allowed) over existing track on layer 0; other layer free */
static void b(bool both){
  board_start(20*MM,20*MM,2U);
  (void)add_track(OWN,0U,at(5*MM,8*MM),at(5*MM,12*MM),0U);
  uint32_t w=add_wall(at(3*MM,5*MM),at(8*MM,15*MM),1U); board.items[w].no_vias=false;
  if(both){ (void)add_track(OWN,1U,at(15*MM,8*MM),at(15*MM,12*MM),0U);
    w=add_wall(at(13*MM,5*MM),at(18*MM,15*MM),1U); board.items[w].no_vias=false;}
  else (void)add_pad(OWN,1U,at(15*MM,10*MM),at(MM,MM),3U);
  route_board(); show(both?"B track in no-tracks both":"B track in no-tracks one"); 
}
/* C: two overlapping areas in one group, order matters */
static void c(bool first){
  board_start(20*MM,20*MM,1U);
  CpBoardPoint big[4]={{5*MM,10*MM},{8*MM,10*MM},{8*MM,10*MM+240*UM},{5*MM,10*MM+240*UM}};
  CpBoardPoint small[4]={{5*MM,10*MM+60*UM},{8*MM,10*MM+60*UM},{8*MM,10*MM+180*UM},{5*MM,10*MM+180*UM}};
  if(first)add_end(0U,1U,shape_of(big,4U,0,true));
  add_end(0U,1U,shape_of(small,4U,0,true));
  if(!first)add_end(0U,1U,shape_of(big,4U,0,true));
  (void)add_pad(OWN,1U,at(15*MM,5*MM),at(MM,MM),1U);
  route_board(); show(first?"C big, small":"C small, big");
}
int main(void){ a(0);a(30000);a(37);a2(30000);b(false);b(true);c(true);c(false);return 0;}
