#include "gen.h"
/* cp_route_check against an own calculation, for copper that the router did not make. */
static Sc A;
static double slack(const Sc*s,CpBoardPoint a,CpBoardPoint b,int w,uint32_t l,bool via){double best=1e18;const CpRouteRule*r=&s->r;for(uint32_t k=0;k<s->s.item_count;++k){const CpRouteItem*m=&s->it[k];if(!via&&!(m->layers>>l&1))continue;bool own=m->net==r->net;double e=dist(a,b,&m->shape),d=e-w/2.0;if(e<=0)d=-1e9;double mc=m->clearance>r->clearance?m->clearance:r->clearance;
  if(m->kind==CP_ROUTE_COPPER){if(own)continue;best=fmin(best,d-mc);if(via)best=fmin(best,(e<=0?-1e9:e-r->via_drill/2.0)-r->hole_clearance);}
  else if(m->kind==CP_ROUTE_HOLE){if(!own)best=fmin(best,d-m->clearance);if(via)best=fmin(best,(e<=0?-1e9:e-r->via_drill/2.0)-r->hole_to_hole);}
  else if(m->kind==CP_ROUTE_AREA){if(via?m->no_vias:m->no_tracks)best=fmin(best,d-m->clearance);}
  else best=fmin(best,d-m->clearance);}return best;}
int main(int argc,char**argv){(void)argc;uint64_t a=strtoull(argv[1],0,10),b=strtoull(argv[2],0,10);uint64_t n=0,ng=0,bad_=0,edgec=0;
 for(uint64_t i=a;i<=b;++i){make(&A,i,1);for(int q=0;q<400;++q){bool via=A.r.via_size>0&&rn(3)==0;CpBoardPoint p=any(),e=p;uint32_t l=rn(A.s.layer_count);if(!(A.r.layers>>l&1))continue;int w=via?A.r.via_size:(rn(2)?A.r.min_width:A.r.min_width+(int)rn(300000));
   if(!via){int32_t d=1+(int32_t)rn(2000000);int sx=(int)rn(3)-1,sy=(int)rn(3)-1;if(!sx&&!sy)sx=1;e=P(p.x+sx*d,p.y+sy*d);if(e.x<OX||e.y<OY||e.x>OX+SZ||e.y>OY+SZ)continue;}
   if(rn(2)&&!via){ /* move to the limit: bisection along a normal */ for(int32_t s_=1<<19;s_;s_>>=1){double g=slack(&A,p,e,w,l,via);int32_t dx=g>0?s_:-s_;CpBoardPoint p2=P(p.x+dx,p.y),e2=P(e.x+dx,e.y);if(p2.x<OX||e2.x<OX||p2.x>OX+SZ||e2.x>OX+SZ)break;double g2=slack(&A,p2,e2,w,l,via);if(fabs(g2)<fabs(g)){p=p2;e=e2;}}}
   CpRouteTrack t={p,e,w,l};CpRouteVia v={p};CpRouteCopper c={&t,via?0:1,&v,via?1:0};CpRouteCheck k;bool ok=cp_route_check(&A.s,&A.r,&c,&k);double g=slack(&A,p,e,w,l,via);++n;ng+=!ok;if(fabs(g)<3)++edgec;
   if((ok&&g<-1.02)||(!ok&&g>0.02)){++bad_;if(bad_<10)printf("DIFF seed %llu via=%d ok=%d slack=%.3f fault=%d item=%u\n",(unsigned long long)i,via,ok,g,k.fault,k.item);}}}
 printf("SUM measured=%llu refused=%llu within 3 nm of the limit=%llu different=%llu\n",(unsigned long long)n,(unsigned long long)ng,(unsigned long long)edgec,(unsigned long long)bad_);return 0;}
