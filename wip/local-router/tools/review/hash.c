/* Hash of all results, with a chosen fill of the memory. */
#include "gen.h"
static Sc A;static Out oa;
static uint64_t h_=1469598103934665603ull;static void H(int64_t v){for(int i=0;i<8;++i){h_^=(uint64_t)(v>>(8*i))&255;h_*=1099511628211ull;}}
int main(int argc,char**argv){uint64_t a=strtoull(argv[1],0,10),b=strtoull(argv[2],0,10);int fill=atoi(argv[3]);size_t mem=(size_t)atol(argv[4]);small=argc>5;
 uint64_t*m=malloc(mem);
 for(uint64_t i=a;i<=b;++i){make(&A,i,1);
  if(fill>=0)memset(m,fill,mem);
  CpRouteMemory k={m,mem};oa.r=(CpRouteResult){.tracks=oa.t,.track_capacity=MT,.vias=oa.v,.via_capacity=MV};(void)cp_route_connect(&A.s,&A.r,&k,&oa.r);
  const CpRouteResult*r=&oa.r;H(r->outcome);H(r->reason);H(r->track_count);H(r->via_count);H(r->partial_track);H(r->partial_via);H(r->missing);H(r->open_from);H(r->open_to);H(r->blocker_count);H(r->step);H(r->length);H((int64_t)r->checked);H((int64_t)r->searched);
  for(uint32_t j=0;j<r->blocker_count;++j)H(r->blockers[j]);for(uint32_t j=0;j<r->track_count;++j){const CpRouteTrack*t=&oa.t[j];H(t->from.x);H(t->from.y);H(t->to.x);H(t->to.y);H(t->width);H(t->layer);}for(uint32_t j=0;j<r->via_count;++j){H(oa.v[j].at.x);H(oa.v[j].at.y);}
  if((i-a)%200==199||i==b)printf("%llu %016llx\n",(unsigned long long)i,(unsigned long long)h_);}
 free(m);return 0;}
