#include "gen.h"
/* The contract of the ends, for scenes with one connection. */
static Sc A;static Out o;
static bool ok(const Sc*s,const CpRouteEnd*e,CpBoardPoint a,uint32_t lay,bool via){
  if(e->shape.count==1)return (lay&e->layers)&&a.x==e->shape.points[0].x&&a.y==e->shape.points[0].y;
  if(!e->shape.filled)return (lay&e->layers)&&pl(a,e->shape.points[0],e->shape.points[1])<=e->shape.radius+1.5;
  if(!in(a,&e->shape)&&edge(a,a,&e->shape)>1.5)return false;
  double g=edge(a,a,&e->shape)+e->shape.radius;
  for(uint32_t l=0;l<s->s.layer_count;++l)if((lay&e->layers)>>l&1){bool tr=s->r.layers>>l&1;double n=(tr?s->r.min_width:s->r.via_size)/2.0;(void)via;if(g>=n-2)return true;}
  return false;}
int main(int argc,char**argv){(void)argc;uint64_t a=strtoull(argv[1],0,10),b=strtoull(argv[2],0,10);uint32_t n=0,bad_=0,ar=0;
 for(uint64_t i=a;i<=b;++i){make(&A,i,1);merge(&A);if(ngroups(&A)!=2)continue;run(&A,&o,CP_ROUTE_MEMORY);if(o.r.outcome!=CP_ROUTE_COMPLETE)continue;++n;uint32_t g=A.en[0].group;bool f=false,t=false,area=false;
  for(uint32_t e=0;e<A.s.end_count;++e){area|=A.en[e].shape.filled;for(uint32_t k=0;k<o.r.track_count+o.r.via_count;++k)for(int z=0;z<2;++z){bool v=k>=o.r.track_count;CpBoardPoint p=v?o.v[k-o.r.track_count].at:(z?o.t[k].to:o.t[k].from);if(ok(&A,&A.en[e],p,v?UINT32_MAX:1u<<o.t[k].layer,v)){if(A.en[e].group==g)f=true;else t=true;}}}
  ar+=area;if(!f||!t){++bad_;printf("END seed %llu f=%d t=%d\n",(unsigned long long)i,f,t);}}
 printf("SUM complete=%u with areas=%u bad=%u\n",n,ar,bad_);return 0;}
