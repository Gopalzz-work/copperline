#include "common.h"
/* Row: foreign / own closed / foreign / own open / foreign. k: number of short tracks of the group behind the wall. */
static void s(int32_t k, uint32_t layers, bool vias){
  board_start(20*MM,20*MM,layers);
  const uint32_t all=(1U<<layers)-1U;
  board.rule.width=150*UM; board.rule.min_width=150*UM; board.rule.clearance=125*UM; if(!vias)board.rule.via_size=0;
  const int32_t x=8*MM+12345, y=5*MM+77;
  for(int32_t i=0;i<5;++i)(void)add_pad(i%2?OWN:OTHER,0U,at(x+(i-3)*510*UM,y),at((i%2?200:620)*UM,2*MM),1U);
  (void)add_block(at(x-1020*UM-50*UM,6300*UM),at(x-1020*UM+50*UM,6500*UM),1U); /* closes the nearer own pad */
  (void)add_block(at(0,3600*UM),at(20*MM,3900*UM),all);
  for(int32_t i=0;i<k;++i)(void)add_track(OWN,0U,at(7*MM+i*10*UM,3300*UM),at(7*MM+i*10*UM+10*UM,3300*UM),0U);
  for(uint32_t i=0;i<board.scene.item_count;++i)board.items[i].clearance=125*UM;
  (void)add_pad(OWN,1U,at(x-1020*UM,8*MM),at(400*UM,400*UM),1U);
  route_board(); char n[80]; snprintf(n,80,"tracks in group=%d layers=%u vias=%d",k,layers,vias); show(n);
}
int main(void){ int ks[]={0,8,16,24,32,48,64,100,200}; for(int l=1;l<=4;l*=2) for(int i=0;i<9;++i) s(ks[i],(uint32_t)l,false);
 for(int i=0;i<9;++i) s(ks[i],4,true);
 return 0;}
