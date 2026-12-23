/* Extreme input that cp_route_input accepts: coordinates, sizes, layers, groups, memory. */
#define _POSIX_C_SOURCE 200809L
#include "fz.h"
#include <time.h>
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
static int32_t big(int32_t lim){uint32_t k=rn(8);if(k==0)return lim;if(k==1)return -lim;if(k==2)return rr(-10,10);if(k==3)return rr(-lim/1000,lim/1000);if(k==4)return lim-rr(0,lim>1000000?1000000:lim);if(k==5)return -lim+rr(0,lim>1000000?1000000:lim);return rr(-lim/2,lim/2)*2;}
static int32_t size_(void){uint32_t k=rn(7);if(k==0)return 0;if(k==1)return 1;if(k==2)return 20000000;if(k==3)return 19999999;if(k==4)return rr(0,20000000);return rr(0,400000);}
static int32_t rad_(void){uint32_t k=rn(6);if(k==0)return 0;if(k==1)return 1;if(k==2)return 50000000;if(k==3)return rr(0,50000000);return rr(0,500000);}
static CpBoardPoint base_;static int32_t spread;
static CpGeomShape sh(Sc*s,int kind){CpBoardPoint q[12];int32_t rad=rad_();int32_t L=1000000000-rad;uint32_t n=kind==1?3+rn(9):1+rn(kind==2?2:6);bool loc=rn(2);
  for(uint32_t i=0;i<n;++i){int64_t x=loc?(int64_t)base_.x+rr(-spread,spread):big(1000000000),y=loc?(int64_t)base_.y+rr(-spread,spread):big(1000000000);if(x>L)x=L;if(x<-L)x=-L;if(y>L)y=L;if(y<-L)y=-L;q[i]=P((int32_t)x,(int32_t)y);if(i&&rn(5)==0)q[i]=q[i-1];}
  if(kind==1&&rn(2)){int32_t a=rn(2)?spread:rr(1,1000);int64_t x=q[0].x,y=q[0].y;int64_t x2=x+a>L?L:x+a,y2=y+a>L?L:y+a;q[1]=P((int32_t)x2,(int32_t)y);q[2]=P((int32_t)x2,(int32_t)y2);q[3]=P((int32_t)x,(int32_t)y2);n=4;}
  return shp(s,q,n,rad,kind==1);}
/* the caller gives ends that overlap the same group: re-seat ends of other groups that overlap */
static bool ov(const CpRouteEnd*a,const CpRouteEnd*b){if(!(a->layers&b->layers))return false;const CpGeomShape*x=&a->shape,*y=&b->shape;double m=1e30;uint32_t n=x->filled?x->count:(x->count>1?x->count-1:1);for(uint32_t i=0;i<n;++i){double d=raw(x->points[i],x->points[(i+1)%x->count],y);m=d<m?d:m;}if(x->filled&&in(y->points[0],x))m=-1;return m-x->radius<=1.0;}
static void merge(Sc*s){uint32_t n=s->s.end_count;bool c=true;while(c){c=false;for(uint32_t i=0;i<n;++i)for(uint32_t k=0;k<i;++k)if(s->en[i].group!=s->en[k].group&&ov(&s->en[i],&s->en[k])){uint32_t o=s->en[i].group,t=s->en[k].group;for(uint32_t j=0;j<n;++j)if(s->en[j].group==o)s->en[j].group=t;c=true;}}}
static Sc A;static Out oa;
int main(int argc,char**argv){uint64_t a=strtoull(argv[1],0,10),b=strtoull(argv[2],0,10);double lim=argc>3?atof(argv[3]):5;uint32_t c[3]={0},re[9]={0},un=0;double worst=0;
 for(uint64_t i=a;i<=b;++i){st=i*0x2545F4914F6CDD1Dull+99;for(int k=0;k<4;++k)(void)rn(2);Sc*s=&A;s->np=0;uint32_t L=rn(4)==0?32:1+rn(6);uint32_t all=L==32?UINT32_MAX:(1u<<L)-1;
  spread=rn(3)?rr(1000,20000000):rr(1,980000000);base_=P(big(980000000),big(980000000));
  CpBoardPoint lo,hi;if(rn(2)){lo=P(-980000000,-980000000);hi=P(980000000,980000000);}else{int64_t e=rn(2)?rr(0,1000):rr(0,60000000);lo=P((int32_t)fmax(-1e9,(double)base_.x-e),(int32_t)fmax(-1e9,(double)base_.y-e));hi=P((int32_t)fmin(1e9,(double)base_.x+e),(int32_t)fmin(1e9,(double)base_.y+(rn(3)?e:0)));}
  s->s=(CpRouteScene){s->it,0,s->en,0,L,{lo,hi}};CpRouteRule*r=&s->r;*r=(CpRouteRule){0};r->net=rn(2)?1:0;r->min_width=size_();if(r->min_width<1)r->min_width=1;r->width=rn(2)?r->min_width:(int32_t)fmin(2e7,(double)r->min_width+size_());r->clearance=size_();
  if(rn(4)){r->via_size=size_();if(r->via_size<2)r->via_size=2;r->via_drill=rn(3)?1+(int32_t)rn((uint32_t)r->via_size-1):r->via_size-1;}r->hole_clearance=size_();r->hole_to_hole=size_();r->layers=rn(2)?all:(rn(all)|1u);
  uint32_t n=rn(30);for(uint32_t k=0;k<n;++k){int kk=(int)rn(4);CpRouteItem*m=item(s,(CpRouteKind)kk,rn(4)==0?1:(rn(2)?CP_BOARD_NONE:rn(3)),rn(2)?all:(rn(all)|1u),sh(s,(int)rn(3)),size_());m->no_tracks=rn(2);m->no_vias=rn(2);}
  uint32_t e=1+rn(rn(4)?8:70);if(e>ME)e=ME;for(uint32_t k=0;k<e;++k)end(s,rn(3)?rn(4):rn(64),rn(2)?all:(rn(all)|1u),sh(s,rn(3)==0?1:2));
  merge(s);
  size_t mem=rn(3)?CP_ROUTE_MIN_MEMORY:(rn(2)?CP_ROUTE_MEMORY:(size_t)CP_ROUTE_MIN_MEMORY+rn(20000000));
  if(argc>4){dumps(s,&oa);printf("mem %zu\n",mem);fflush(stdout);}
  double t=now();run(s,&oa,mem);t=now()-t;worst=t>worst?t:worst;c[oa.r.outcome]++;re[oa.r.reason]++;if(argc>4)dumps(s,&oa);
  if(oa.r.outcome==CP_ROUTE_REFUSED)printf("seed %llu refused %s\n",(unsigned long long)i,oa.r.detail);
  if(t>lim)printf("SLOW seed %llu %.1f s\n",(unsigned long long)i,t);
  if(!safe(s,&oa)){++un;printf("UNSAFE seed %llu %s\n",(unsigned long long)i,why);}
  if(oa.r.reason==CP_ROUTE_CHECK_FAILED)printf("CHECK_FAILED seed %llu\n",(unsigned long long)i);
  if(oa.r.outcome==CP_ROUTE_PARTIAL&&(oa.r.reason==CP_ROUTE_REASON_NONE||oa.r.open_from>=e||oa.r.open_to>=e))printf("NOREASON seed %llu\n",(unsigned long long)i);
  {double w=0;if(oa.r.outcome&&oa.r.track_count+oa.r.via_count<600){uint32_t left=groups_left(s,&oa,oa.r.partial_track,oa.r.partial_via);if(left!=oa.r.missing+1)printf("CONN seed %llu left=%u missing=%u\n",(unsigned long long)i,left,oa.r.missing);}if(!corners(s,&oa,&w))printf("CORNER seed %llu %s\n",(unsigned long long)i,why);}
  fflush(stdout);}
 printf("SUM refused=%u complete=%u partial=%u unsafe=%u worst=%.2fs",c[0],c[1],c[2],un,worst);for(int i=0;i<9;++i)printf(" %s=%u",RE[i],re[i]);puts("");return 0;}
