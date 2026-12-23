#include "route_testing.h"
/* large boards: after a partial result, no two open groups can be connected by a call with only these two */
static CpRouteTrack t0[TEST_TRACKS]; static CpRouteVia v0[TEST_VIAS]; static CpRouteEnd e0[TEST_ENDS]; static CpBoardPoint vp[TEST_VIAS], tp[2*TEST_TRACKS];
int main(int c, char **v){ int lo=atoi(v[1]), hi=atoi(v[2]); int part=0, bad=0, comp=0, lost=0, badb=0; int why[10]={0};
 for(int s=lo;s<=hi;s++){ random_start((uint64_t)s); int32_t side=(40+random_below(200))*MM; int L=1+random_below(2); board_start(side,side,(uint32_t)L);
  if(random_below(3)==0) board.rule.via_size=0;
  memory_size = random_below(2)?CP_ROUTE_MIN_MEMORY:CP_ROUTE_MEMORY;
  int n=3+random_below(10);
  int walls=3+random_below(14);
  for(int i=0;i<walls;i++){ int32_t x=random_below(side), y=random_below(side); int32_t len=5*MM+random_below(side); int d=random_below(2); int32_t gap=300*UM+random_below(900*UM);
    int32_t e=(d?x:y)+len; if(e>side) e=side; uint32_t l=(uint32_t)random_below(L);
    int32_t g=(d?x:y)+random_below(len);
    if(random_below(2)||g+gap>=e||g-gap<=(d?x:y)) add_track(OTHER,0U,at(x,y),d?at(e,y):at(x,e),l);
    else { add_track(OTHER,0U,at(x,y),d?at(g-gap/2-100*UM,y):at(x,g-gap/2-100*UM),l); add_track(OTHER,0U,d?at(g+gap/2+100*UM,y):at(x,g+gap/2+100*UM),d?at(e,y):at(x,e),l);} }
  for(int i=0;i<n;i++){ int32_t x=MM+random_below(side-2*MM), y=MM+random_below(side-2*MM); uint32_t ls=random_below(3)==0?(1U<<L)-1U:1U<<random_below(L); add_pad(OWN,(uint32_t)i,at(x,y),at(600*UM,600*UM),ls);
    if(random_below(4)==0){ int32_t in=700*UM, o=900*UM; int32_t w=random_below(5)*100*UM+500*UM; uint32_t al=(1U<<L)-1U; add_block(at(x-o,y-o),at(x+o,y-in),al); add_block(at(x-o,y+in),at(x+o,y+o),al); add_block(at(x-o,y-o),at(x-in,y+o),al); int32_t off=random_below(in); add_block(at(x+in,y-o),at(x+o,y+off-w/2),al); add_block(at(x+in,y+off+w/2),at(x+o,y+o),al);} }
  route_board(); if(!result_is_correct()){ printf("seed %d incorrect\n",s); badb++; }
  if(board.outcome==CP_ROUTE_COMPLETE){comp++;continue;}
  part++; lost+=(int)board.result.missing; why[board.result.reason]++;
  CpRouteResult r=board.result; uint32_t nt=r.partial_track, nv=r.partial_via; memcpy(t0,board.tracks,sizeof t0); memcpy(v0,board.vias,sizeof v0); memcpy(e0,board.ends,sizeof e0); uint32_t ne=board.scene.end_count, ni=board.scene.item_count;
  int comp_of[64]; connected_ends(nt,nv); for(uint32_t i=0;i<ne;i++){ comp_of[i]=(int)i; for(uint32_t k=0;k<i;k++) if(are_connected(i,k)){comp_of[i]=comp_of[k];break;} }
  int found=0;
  for(uint32_t a=0;a<ne&&!found;a++) for(uint32_t b=a+1;b<ne&&!found;b++) if(comp_of[a]==(int)a&&comp_of[b]==(int)b){ 
    uint32_t m=0; for(uint32_t i=0;i<ne;i++) if(comp_of[i]==(int)a||comp_of[i]==(int)b){ board.ends[m]=e0[i]; board.ends[m].group=comp_of[i]==(int)b; m++; }
    /* other copper of the first result: the vias as holes */
    uint32_t it=ni; for(uint32_t i=0;i<nv;i++){ vp[i]=v0[i].at; CpRouteItem h={0}; h.kind=CP_ROUTE_HOLE; h.layers=(1U<<L)-1U; h.net=OWN; h.object=it; h.shape=(CpGeomShape){&vp[i],1U,150*UM,false}; board.items[it++]=h; }
    board.scene.item_count=it; board.scene.end_count=m; route_board(); if(board.outcome==CP_ROUTE_COMPLETE) found=1; board.scene.item_count=ni; 
    if(found) printf("seed %d mem %zu side %d: %u-%u has a way, reason was %d step %d missing %u of %u\n",s,memory_size>>20,side/MM,a,b,r.reason,r.step,r.missing,r.connections); }
  bad+=found; memcpy(board.ends,e0,sizeof e0);
 }
 printf("complete %d partial %d (missing %d) with a pair that has a way %d incorrect %d; reasons closed %d noway %d region %d limit %d fail %d layer %d\n",comp,part,lost,bad,badb,why[3],why[4],why[5],why[6],why[7],why[8]); return 0; }
