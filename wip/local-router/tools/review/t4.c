#include "common.h"
/* QFN-like row: own pad between two foreign pads, exact exit; the own group also has a line of k short tracks near by, closed in by nothing: they are behind a wall of other copper. */
static void s(int32_t k, uint32_t layers, bool vias){
  board_start(20*MM,20*MM,layers);
  const uint32_t all=(1U<<layers)-1U;
  board.rule.width=150*UM; board.rule.min_width=150*UM; board.rule.clearance=125*UM; if(!vias)board.rule.via_size=0;
  const int32_t x=8*MM+12345, y=5*MM+77;
  (void)add_pad(OTHER,0U,at(x-510*UM,y),at(620*UM,2*MM),1U);
  (void)add_pad(OWN,0U,at(x,y),at(200*UM,2*MM),1U);
  (void)add_pad(OTHER,0U,at(x+510*UM,y),at(620*UM,2*MM),1U);
  (void)add_block(at(0,3500*UM),at(20*MM,3800*UM),all);  /* closes the upper side */
  (void)add_block(at(3*MM,3500*UM),at(x-800*UM,5*MM),1U);
  /* the short tracks of the group, above the block */
  for(int32_t i=0;i<k;++i)(void)add_track(OWN,0U,at(7*MM+i*20*UM,2500*UM),at(7*MM+i*20*UM+20*UM,2500*UM),0U);
  for(uint32_t i=0;i<board.scene.item_count;++i)board.items[i].clearance=125*UM;
  (void)add_pad(OWN,1U,at(x-1020*UM,8*MM),at(400*UM,400*UM),1U);
  route_board(); char n[80]; snprintf(n,80,"tracks in group=%d layers=%u vias=%d",k,layers,vias); show(n);
}
int main(void){ int ks[]={0,8,16,24,32,48,64,100,200}; for(int l=1;l<=4;l*=2) for(int i=0;i<9;++i) s(ks[i],(uint32_t)l,false);
 for(int i=0;i<9;++i) s(ks[i],4,true);
 return 0;}
