#include "common.h"
static void a(int32_t off, bool wall, bool diag){
  board_start(20*MM,20*MM,2U);
  board.rule.layers=1U;
  (void)add_pad(OWN,0U,at(5*MM,10*MM),at(MM,MM),1U);
  (void)add_track(OWN,1U,at(12*MM+off,5*MM),at(12*MM+off+(diag?3*MM:0),15*MM),1U);
  /* vias allowed only left of the middle line of the track */
  if(wall){ uint32_t w=add_wall(at(12*MM+off-5*UM+300*UM,0),at(20*MM,20*MM),3U); board.items[w].no_tracks=false;}
  route_board(); char n[64]; snprintf(n,64,"A off=%d wall=%d diag=%d",off,wall,diag); show(n); dump();
}
int main(void){ a(30000,false,false); a(30000,true,false); a(60000,true,false); a(30000,false,true);a(30000,true,true);return 0;}
