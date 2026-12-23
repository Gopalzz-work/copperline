/* Own fuzz scenes and an own check. Only cp_route_connect of the engine is used. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "route.h"
#define UM 1000
#define MM 1000000
enum{MI=400,ME=80,MP=20000,MT=4096,MV=512};
typedef struct {CpRouteItem it[MI]; CpRouteEnd en[ME]; CpBoardPoint p[MP]; uint32_t np; CpRouteScene s; CpRouteRule r;} Sc;
typedef struct {CpRouteTrack t[MT]; CpRouteVia v[MV]; CpRouteResult r;} Out;
static uint64_t st; 
static uint32_t rn(uint32_t n){st^=st<<13;st^=st>>7;st^=st<<17;return (uint32_t)((st*0x9E3779B97F4A7C15ull)>>33)%n;}
static int32_t rr(int32_t a,int32_t b){return a+(int32_t)rn((uint32_t)(b-a+1));}
static CpBoardPoint P(int32_t x,int32_t y){CpBoardPoint q={x,y};return q;}
static CpGeomShape shp(Sc*s,const CpBoardPoint*q,uint32_t n,int32_t rad,bool f){CpBoardPoint*c=&s->p[s->np];memcpy(c,q,n*sizeof*q);s->np+=n;CpGeomShape h={c,n,rad,f};return h;}
static CpRouteItem*item(Sc*s,CpRouteKind k,uint32_t net,uint32_t lay,CpGeomShape h,int32_t cl){CpRouteItem*i=&s->it[s->s.item_count];*i=(CpRouteItem){k,lay,net,s->s.item_count,h,cl,true,true};s->s.item_count++;return i;}
static void end(Sc*s,uint32_t g,uint32_t lay,CpGeomShape h){s->en[s->s.end_count]=(CpRouteEnd){h,lay,g};s->s.end_count++;}
/* ---- geometry ---- */
static double pl(CpBoardPoint p,CpBoardPoint a,CpBoardPoint b){double dx=(double)b.x-a.x,dy=(double)b.y-a.y,px=(double)p.x-a.x,py=(double)p.y-a.y,q=dx*dx+dy*dy,t=q>0?(px*dx+py*dy)/q:0;if(t<=0)return hypot(px,py);if(t>=1)return hypot((double)p.x-b.x,(double)p.y-b.y);return fabs(dx*py-dy*px)/sqrt(q);}
static double cr(CpBoardPoint a,CpBoardPoint b,CpBoardPoint c){return ((double)b.x-a.x)*((double)c.y-a.y)-((double)b.y-a.y)*((double)c.x-a.x);}
static bool xx(CpBoardPoint a,CpBoardPoint b,CpBoardPoint c,CpBoardPoint d){double p=cr(a,b,c),q=cr(a,b,d),r=cr(c,d,a),s=cr(c,d,b);return ((p>0&&q<0)||(p<0&&q>0))&&((r>0&&s<0)||(r<0&&s>0));}
static bool in(CpBoardPoint p,const CpGeomShape*h){bool o=false;for(uint32_t i=0,j=h->count-1;i<h->count;j=i++){CpBoardPoint a=h->points[i],b=h->points[j];if((a.y>p.y)!=(b.y>p.y)){double x=((double)b.x-a.x)*((double)p.y-a.y)/((double)b.y-a.y)+a.x;if(p.x<x)o=!o;}}return o;}
static double edge(CpBoardPoint a,CpBoardPoint b,const CpGeomShape*h){double m=pl(h->points[0],a,b);uint32_t n=h->filled?h->count:h->count-1;for(uint32_t i=0;i<n;++i){CpBoardPoint c=h->points[i],d=h->points[(i+1)%h->count];if(xx(a,b,c,d))return 0;m=fmin(m,fmin(fmin(pl(a,c,d),pl(b,c,d)),fmin(pl(c,a,b),pl(d,a,b))));}return m;}
/* distance from the line a-b to the copper of h; 0 on the copper */
static double dist(CpBoardPoint a,CpBoardPoint b,const CpGeomShape*h){if(h->filled&&(in(a,h)||in(b,h)))return 0;double m=edge(a,b,h)-h->radius;return m<0?0:m;}
/* same, negative depth allowed for lines */
static double raw(CpBoardPoint a,CpBoardPoint b,const CpGeomShape*h){double m=edge(a,b,h);if(h->filled&&(in(a,h)||in(b,h)))m=0;return m-h->radius;}
static char why[300];
static bool bad(const char*t,uint32_t i,uint32_t k,double d,double n){snprintf(why,300,"%s new=%u item=%u found=%.3f needed=%.3f",t,i,k,d,n);return false;}
#define TOL 1.0
static bool safe(const Sc*s,const Out*o){
  const CpRouteRule*r=&s->r;const CpRouteScene*c=&s->s;
  for(uint32_t i=0;i<o->r.track_count;++i){const CpRouteTrack*t=&o->t[i];int64_t dx=llabs((int64_t)t->to.x-t->from.x),dy=llabs((int64_t)t->to.y-t->from.y);
    if((dx&&dy&&dx!=dy)||(!dx&&!dy))return bad("angle",i,0,0,0);
    if(t->width!=r->width&&t->width!=r->min_width)return bad("width",i,0,t->width,r->min_width);
    if(t->layer>=c->layer_count||!(r->layers>>t->layer&1))return bad("layer",i,0,t->layer,0);
    CpBoardPoint q[2]={t->from,t->to};for(int k=0;k<2;++k)if(q[k].x<c->region.min.x||q[k].x>c->region.max.x||q[k].y<c->region.min.y||q[k].y>c->region.max.y)return bad("region",i,0,0,0);
    for(uint32_t k=0;k<c->item_count;++k){const CpRouteItem*m=&c->items[k];if(!(m->layers>>t->layer&1))continue;bool own=m->net==r->net;double need;
      if(m->kind==CP_ROUTE_COPPER){if(own)continue;need=m->clearance>r->clearance?m->clearance:r->clearance;}
      else if(m->kind==CP_ROUTE_HOLE){if(own)continue;need=m->clearance;}
      else if(m->kind==CP_ROUTE_AREA){if(!m->no_tracks)continue;need=m->clearance;}
      else need=m->clearance;
      double d=dist(t->from,t->to,&m->shape)-t->width/2.0;if(d<need-TOL||(need>0&&d<=0))return bad("track clearance",i,k,d,need);}
  }
  for(uint32_t i=0;i<o->r.via_count;++i){CpBoardPoint a=o->v[i].at;if(r->via_size<=0)return bad("via not allowed",i,0,0,0);
    if(a.x<c->region.min.x||a.x>c->region.max.x||a.y<c->region.min.y||a.y>c->region.max.y)return bad("via region",i,0,0,0);
    for(uint32_t k=0;k<c->item_count;++k){const CpRouteItem*m=&c->items[k];bool own=m->net==r->net;double e=dist(a,a,&m->shape),co=e-r->via_size/2.0,ho=e-r->via_drill/2.0;
      if(m->kind==CP_ROUTE_COPPER){if(own)continue;double n=m->clearance>r->clearance?m->clearance:r->clearance;if(co<n-TOL)return bad("via copper",i,k,co,n);if(ho<r->hole_clearance-TOL)return bad("via hole-copper",i,k,ho,r->hole_clearance);}
      else if(m->kind==CP_ROUTE_HOLE){if(ho<r->hole_to_hole-TOL)return bad("via hole-hole",i,k,ho,r->hole_to_hole);if(!own&&co<m->clearance-TOL)return bad("via copper-hole",i,k,co,m->clearance);}
      else if(m->kind==CP_ROUTE_AREA){if(m->no_vias&&co<m->clearance-TOL)return bad("via area",i,k,co,m->clearance);}
      else if(co<m->clearance-TOL)return bad("via edge",i,k,co,m->clearance);}
    for(uint32_t k=0;k<i;++k){double h=hypot((double)a.x-o->v[k].at.x,(double)a.y-o->v[k].at.y)-r->via_drill;if(h<r->hole_to_hole-TOL)return bad("two new holes",i,k,h,r->hole_to_hole);}
  }
  return true;}
/* ---- connection ---- */
static uint32_t par[ME+MT+MV];
static uint32_t fnd(uint32_t i){while(par[i]!=i)i=par[i];return i;}
typedef struct{CpBoardPoint a,b;double rad;uint32_t lay;}Cu;
static bool touch_end(const Cu*c,const CpRouteEnd*e,double half){if(!(c->lay&e->layers))return false;return raw(c->a,c->b,&e->shape)-c->rad<=-half+1.5;}
static double seg(const Cu*x,const Cu*y){CpBoardPoint q[2]={y->a,y->b};CpGeomShape h={q,2,0,false};return edge(x->a,x->b,&h);}
static uint32_t groups_left(const Sc*s,const Out*o,uint32_t nt,uint32_t nv){
  uint32_t E=s->s.end_count,n=E+nt+nv;double half=s->r.min_width/2.0;static Cu c[MT+MV];
  for(uint32_t i=0;i<n;++i)par[i]=i;
  for(uint32_t i=0;i<nt;++i)c[i]=(Cu){o->t[i].from,o->t[i].to,o->t[i].width/2.0,1u<<o->t[i].layer};
  for(uint32_t i=0;i<nv;++i)c[nt+i]=(Cu){o->v[i].at,o->v[i].at,s->r.via_size/2.0,UINT32_MAX};
  for(uint32_t i=0;i<E;++i)for(uint32_t k=0;k<i;++k)if(s->en[i].group==s->en[k].group)par[fnd(i)]=fnd(k);
  for(uint32_t i=0;i<nt+nv;++i){for(uint32_t k=0;k<E;++k)if(touch_end(&c[i],&s->en[k],half))par[fnd(E+i)]=fnd(k);
    for(uint32_t k=0;k<i;++k)if(c[i].lay&c[k].lay&&seg(&c[i],&c[k])-c[i].rad-c[k].rad<=-half+1.5)par[fnd(E+i)]=fnd(E+k);}
  uint32_t cnt=0;for(uint32_t i=0;i<E;++i){bool first=true;for(uint32_t k=0;k<i;++k)if(fnd(k)==fnd(i))first=false;cnt+=first;}
  return cnt;}
static uint32_t ngroups(const Sc*s){uint64_t b=0;for(uint32_t i=0;i<s->s.end_count;++i)b|=1ull<<s->en[i].group;return (uint32_t)__builtin_popcountll(b);}
/* each complete connection: the corners; angle between consecutive tracks */
static bool corners(const Sc*s,const Out*o,double*worst){
  for(uint32_t i=1;i<o->r.track_count;++i){const CpRouteTrack*a=&o->t[i-1],*b=&o->t[i];if(a->layer!=b->layer||a->to.x!=b->from.x||a->to.y!=b->from.y)continue;
    double ax=(double)a->to.x-a->from.x,ay=(double)a->to.y-a->from.y,bx=(double)b->to.x-b->from.x,by=(double)b->to.y-b->from.y;double k=(ax*bx+ay*by)/(hypot(ax,ay)*hypot(bx,by));
    if(k<0.707){bool j=false;for(uint32_t e=0;e<s->s.end_count;++e)if((s->en[e].layers>>a->layer&1)&&dist(a->to,a->to,&s->en[e].shape)<=0)j=true;for(uint32_t q=0;q+1<i;++q)if(o->t[q].layer==a->layer&&pl(a->to,o->t[q].from,o->t[q].to)<=o->t[q].width/2.0)j=true;
      for(uint32_t q=0;q<o->r.via_count;++q)if(o->v[q].at.x==a->to.x&&o->v[q].at.y==a->to.y)j=true;
      if(!j){*worst=k;snprintf(why,300,"corner at track %u cos=%.3f",i,k);return false;}}}
  return true;}
static const char*const RE[]={"NONE","BAD_INPUT","TOO_LARGE","END_CLOSED","NO_WAY","REGION","WORK_LIMIT","CHECK_FAILED","NO_LAYER"};
static uint64_t mem0[CP_ROUTE_MEMORY/8];
static void run(const Sc*s,Out*o,size_t mem){CpRouteMemory m={mem0,mem};o->r=(CpRouteResult){.tracks=o->t,.track_capacity=MT,.vias=o->v,.via_capacity=MV};(void)cp_route_connect(&s->s,&s->r,&m,&o->r);}
static void dumps(const Sc*s,const Out*o){
  printf("  rule w=%d min=%d cl=%d via=%d/%d hc=%d hh=%d lay=%x region (%d,%d)-(%d,%d) layers=%u\n",s->r.width,s->r.min_width,s->r.clearance,s->r.via_size,s->r.via_drill,s->r.hole_clearance,s->r.hole_to_hole,s->r.layers,s->s.region.min.x,s->s.region.min.y,s->s.region.max.x,s->s.region.max.y,s->s.layer_count);
  for(uint32_t i=0;i<s->s.item_count;++i){const CpRouteItem*m=&s->it[i];printf("  I%u k=%d lay=%x net=%d cl=%d nt=%d nv=%d r=%d f=%d:",i,m->kind,m->layers,(int)m->net,m->clearance,m->no_tracks,m->no_vias,m->shape.radius,m->shape.filled);for(uint32_t k=0;k<m->shape.count;++k)printf(" %d,%d",m->shape.points[k].x,m->shape.points[k].y);puts("");}
  for(uint32_t i=0;i<s->s.end_count;++i){const CpRouteEnd*m=&s->en[i];printf("  E%u g=%u lay=%x r=%d f=%d:",i,m->group,m->layers,m->shape.radius,m->shape.filled);for(uint32_t k=0;k<m->shape.count;++k)printf(" %d,%d",m->shape.points[k].x,m->shape.points[k].y);puts("");}
  const CpRouteResult*r=&o->r;printf("  -> out=%d %s detail=%s conn=%u miss=%u step=%d from=%u to=%u part=%u/%u blk=",r->outcome,RE[r->reason],r->detail,r->connections,r->missing,r->step,r->open_from,r->open_to,r->partial_track,r->partial_via);for(uint32_t i=0;i<r->blocker_count;++i)printf("%u ",r->blockers[i]);puts("");
  for(uint32_t i=0;i<r->track_count;++i)printf("  T%u L%u w%d %d,%d -> %d,%d\n",i,o->t[i].layer,o->t[i].width,o->t[i].from.x,o->t[i].from.y,o->t[i].to.x,o->t[i].to.y);
  for(uint32_t i=0;i<r->via_count;++i)printf("  V%u %d,%d\n",i,o->v[i].at.x,o->v[i].at.y);}
