#include "common.h"
static void novia(int32_t x0,int32_t y0,int32_t x1,int32_t y1){uint32_t w=add_wall(at(x0,y0),at(x1,y1),7U);board.items[w].no_tracks=false;}
static void s(int32_t slack,int32_t off,uint32_t cg){
  board_start(20*MM,20*MM,3U);
  const int32_t h=300*UM+slack; const int32_t c=10*MM;
  novia(0,0,20*MM,c-h);novia(0,c+h,20*MM,20*MM);novia(0,c-h,c-h,c+h);novia(c+h,c-h,20*MM,c+h);
  const uint32_t ga=cg==0U?1U:0U;
  (void)add_pad(OWN,cg,at(c+off,8*MM+off),at(600*UM,600*UM),1U);      /* C, layer 0 */
  (void)add_pad(OWN,ga,at(6*MM,c),at(600*UM,600*UM),2U);  /* A, layer 1 */
  (void)add_pad(OWN,2U,at(14*MM,c),at(600*UM,600*UM),4U); /* B, layer 2 */
  const int32_t L=8500*UM,H=11500*UM,T=6500*UM,w=100*UM;
  (void)add_block(at(L,T),at(H,T+w),1U);(void)add_block(at(L,H-w),at(H,H),1U);(void)add_block(at(L,T),at(L+w,H),1U);(void)add_block(at(H-w,T),at(H,H),1U);
  route_board();char n[70];snprintf(n,70,"window +-%d um, C off %d nm, C group %u",slack/UM,off,cg);show(n);dump();
}
int main(void){s(5*UM,12500,0U);s(5*UM,12500,1U);s(5*UM,0,0U);s(40*UM,12500,0U);return 0;}
