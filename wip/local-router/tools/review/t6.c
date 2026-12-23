#include "common.h"
static uint32_t free_vias(uint32_t w){board.items[w].no_vias=false;return w;}
static void b(int off,bool pads){
  board_start(20*MM,20*MM,2U);
  int32_t o=off;
  if(pads)(void)add_pad(OWN,0U,at(5*MM+o,10*MM+o),at(MM,MM),1U); else (void)add_track(OWN,0U,at(5*MM+o,8*MM+o),at(5*MM+o,12*MM+o),0U);
  free_vias(add_wall(at(3*MM,5*MM),at(8*MM,15*MM),1U));
  if(pads)(void)add_pad(OWN,1U,at(15*MM,10*MM),at(MM,MM),1U); else (void)add_track(OWN,1U,at(15*MM,8*MM),at(15*MM,12*MM),0U);
  free_vias(add_wall(at(13*MM,5*MM),at(18*MM,15*MM),1U));
  route_board(); char n[80]; snprintf(n,80,"both %s in no-tracks off=%d",pads?"pads":"tracks",off); show(n); 
}
static void one(int off){
  board_start(20*MM,20*MM,2U);
  (void)add_track(OWN,0U,at(5*MM+off,8*MM+off),at(5*MM+off,12*MM+off),0U);
  free_vias(add_wall(at(3*MM,5*MM),at(8*MM,15*MM),1U));
  (void)add_pad(OWN,1U,at(15*MM,10*MM),at(MM,MM),3U);
  route_board(); char n[80]; snprintf(n,80,"track in no-tracks, free pad off=%d",off); show(n);
}
/* area (zone) in a place without tracks: a via may be anywhere in it */
static void area(int off){
  board_start(20*MM,20*MM,2U);
  CpBoardPoint z[4]={{4*MM+off,8*MM},{7*MM+off,8*MM},{7*MM+off,12*MM},{4*MM+off,12*MM}};
  add_end(0U,1U,shape_of(z,4U,0,true));
  free_vias(add_wall(at(3*MM,5*MM),at(8*MM,15*MM),1U));
  (void)add_pad(OWN,1U,at(15*MM,10*MM),at(MM,MM),3U);
  route_board(); char n[80]; snprintf(n,80,"area in no-tracks, free pad off=%d",off); show(n);
}
/* a no-tracks area on BOTH layers around: control */
int main(void){int of[]={0,37,12345,30000};for(int i=0;i<4;++i){b(of[i],true);b(of[i],false);one(of[i]);area(of[i]);}return 0;}
