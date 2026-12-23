#include "route_testing.h"
#include "route_inner.h"
static const char *const reasons[]={"NONE","BAD_INPUT","TOO_LARGE","END_CLOSED","NO_WAY","REGION","WORK_LIMIT","CHECK_FAILED","NO_LAYER"};
static const char *const outs[]={"REFUSED","COMPLETE","PARTIAL"};
static void show(const char*name){
  const CpRouteResult*r=&board.result;
  printf("%-34s %s %s detail=%s conn=%u miss=%u tracks=%u vias=%u ptrack=%u step=%d len=%.3f from=%u to=%u blockers=%u[",name,outs[r->outcome],reasons[r->reason],r->detail,r->connections,r->missing,r->track_count,r->via_count,r->partial_track,r->step,(double)r->length/1e6,r->open_from,r->open_to,r->blocker_count);
  for(uint32_t i=0;i<r->blocker_count&&i<8;++i)printf("%u ",r->blockers[i]);
  printf("]%s correct=%d\n",r->more_blockers?"+":"",result_is_correct());
}
static __attribute__((unused)) void dump(void){
  for(uint32_t i=0;i<board.result.track_count;++i){const CpRouteTrack*t=&board.tracks[i];printf("   T L%u w%d (%d,%d)->(%d,%d)\n",t->layer,t->width,t->from.x,t->from.y,t->to.x,t->to.y);}
  for(uint32_t i=0;i<board.result.via_count;++i)printf("   V (%d,%d)\n",board.vias[i].at.x,board.vias[i].at.y);
}
