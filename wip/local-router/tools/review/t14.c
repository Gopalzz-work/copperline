#define _POSIX_C_SOURCE 200809L
#include "common.h"
#include <time.h>
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
int main(void){ /* a board cut in two halves by one track of another net */
 for(int32_t mm=10;mm<=100;mm+=(mm<40?10:30))for(uint32_t l=1;l<=2;++l){board_start(mm*MM,mm*MM,l);
  (void)add_pad(OWN,0U,at(mm*MM/2-2*MM,mm*MM/2),at(600*UM,600*UM),1U);(void)add_pad(OWN,1U,at(mm*MM/2+2*MM+7,mm*MM/2),at(600*UM,600*UM),1U);
  for(uint32_t k=0;k<l;++k)(void)add_track(OTHER,0U,at(mm*MM/2,0),at(mm*MM/2,mm*MM),k);
  double t=now();route_board();t=now()-t;printf("%d mm, %u layers, %u items: %.2f s, %s, searched %llu\n",mm,l,board.scene.item_count,t,reasons[board.result.reason],(unsigned long long)board.result.searched);}
 return 0;}
