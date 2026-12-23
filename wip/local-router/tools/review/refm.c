#include "gen.h"
/* Own reference: flood on a 25 um grid with an additional distance of 36 um. */
enum{ST=25000,SD=200,PT=SD*SD};
static uint8_t F[4][PT]; /*1 track closed,2 via closed,4 seen,8 goal*/
static uint32_t Q[4*PT];static double SL=36000;
static bool trk(const Sc*s,uint32_t l,CpBoardPoint a){const CpRouteRule*r=&s->r;if(!(r->layers>>l&1))return false;for(uint32_t k=0;k<s->s.item_count;++k){const CpRouteItem*m=&s->it[k];if(!(m->layers>>l&1))continue;bool own=m->net==1;double n;if(m->kind==CP_ROUTE_COPPER){if(own)continue;n=m->clearance>r->clearance?m->clearance:r->clearance;}else if(m->kind==CP_ROUTE_HOLE){if(own)continue;n=m->clearance;}else if(m->kind==CP_ROUTE_AREA){if(!m->no_tracks)continue;n=m->clearance;}else n=m->clearance;
   if(dist(a,a,&m->shape)<n+r->min_width/2.0+SL)return false;}return true;}
static bool via(const Sc*s,CpBoardPoint a){const CpRouteRule*r=&s->r;if(!r->via_size)return false;for(uint32_t k=0;k<s->s.item_count;++k){const CpRouteItem*m=&s->it[k];bool own=m->net==1;double e=dist(a,a,&m->shape)-SL,co=e-r->via_size/2.0,ho=e-r->via_drill/2.0;
   if(m->kind==CP_ROUTE_COPPER){if(own)continue;double n=m->clearance>r->clearance?m->clearance:r->clearance;if(co<n||ho<r->hole_clearance)return false;}else if(m->kind==CP_ROUTE_HOLE){if(ho<r->hole_to_hole||(!own&&co<m->clearance))return false;}else if(m->kind==CP_ROUTE_AREA){if(m->no_vias&&co<m->clearance)return false;}else if(co<m->clearance)return false;}return true;}
static bool one(const Sc*s,const CpRouteEnd*e,CpBoardPoint a,uint32_t l){ /* can new copper end here on e */
  double d=raw(a,a,&e->shape);if(e->shape.filled){if(!in(a,&e->shape))return false;CpGeomShape h=e->shape;h.filled=true;double g=pl(h.points[0],a,a);for(uint32_t i=0;i<h.count;++i)g=fmin(g,pl(a,h.points[i],h.points[(i+1)%h.count]));return g>=((s->r.layers>>l&1)?s->r.min_width:s->r.via_size)/2.0+SL;}
  if(e->shape.count==1)return hypot((double)a.x-e->shape.points[0].x,(double)a.y-e->shape.points[0].y)<=17700;(void)d;
  return pl(a,e->shape.points[0],e->shape.points[1])<=17700;}
/* 1: way, 0 none */
static int way(const Sc*s,uint64_t from,uint64_t to){int32_t w=SZ/ST+1;if(w>SD)w=SD;uint32_t n=0;
  for(uint32_t l=0;l<s->s.layer_count;++l)for(int32_t i=0;i<w*w;++i){CpBoardPoint a=P(OX+i%w*ST,OY+i/w*ST);F[l][i]=0;if(!trk(s,l,a))F[l][i]|=1;if(l==0){if(!via(s,a))F[0][i]|=2;}else F[l][i]|=F[0][i]&2;}
  for(uint32_t l=0;l<s->s.layer_count;++l)for(int32_t i=0;i<w*w;++i){if((F[l][i]&3)==3)continue;CpBoardPoint a=P(OX+i%w*ST,OY+i/w*ST);for(uint32_t e=0;e<s->s.end_count;++e){const CpRouteEnd*x=&s->en[e];if(!(x->layers>>l&1))continue;bool f=from>>x->group&1,t=to>>x->group&1;if(!f&&!t)continue;if(!one(s,x,a,l))continue;if(t)F[l][i]|=8;if(f&&!(F[l][i]&4)){F[l][i]|=4;Q[n++]=l*PT+(uint32_t)i;}}}
  for(uint32_t q=0;q<n;++q){uint32_t l=Q[q]/PT;int32_t i=(int32_t)(Q[q]%PT);if(F[l][i]&8)return 1;int32_t c=i%w,r=i/w;
    if(!(F[l][i]&1))for(int k=0;k<9;++k){int32_t cc=c+k%3-1,rr_=r+k/3-1;if(cc<0||rr_<0||cc>=w||rr_>=w)continue;int32_t j=rr_*w+cc;if(F[l][j]&5)continue;F[l][j]|=4;Q[n++]=l*PT+(uint32_t)j;}
    if(!(F[l][i]&2))for(uint32_t m=0;m<s->s.layer_count;++m)if(!(F[m][i]&4)){F[m][i]|=4;Q[n++]=m*PT+(uint32_t)i;}}
  return 0;}
static Sc A;static Out oa;

static Sc C;
int main(int argc,char**argv){uint64_t a=strtoull(argv[1],0,10),b=strtoull(argv[2],0,10);bool d=argc>3;small=true;uint32_t n=0,w=0,p=0;uint32_t re[9]={0},bad_[9]={0};
 for(uint64_t i=a;i<=b;++i){make(&A,i,1);if(A.r.width>400*UM)A.r.width=400*UM;if(rn(2))A.s.item_count=A.s.item_count*rn(100)/100;merge(&A);if(ngroups(&A)<3)continue;++n;run(&A,&oa,CP_ROUTE_MEMORY);if(oa.r.outcome!=CP_ROUTE_PARTIAL||oa.r.reason==CP_ROUTE_WORK_LIMIT)continue;++p;re[oa.r.reason]++;
   if(A.s.end_count+oa.r.partial_track+oa.r.partial_via>ME)continue;
   (void)groups_left(&A,&oa,oa.r.partial_track,oa.r.partial_via);uint32_t E=A.s.end_count,nt=oa.r.partial_track,nv=oa.r.partial_via,ids[ME],m=0;
   if(fnd(oa.r.open_from)==fnd(oa.r.open_to))printf("OPEN seed %llu open_from and open_to are connected\n",(unsigned long long)i);
   C=A;C.s.items=C.it;C.s.ends=C.en;
   for(uint32_t k=0;k<nt;++k){CpBoardPoint q[2]={oa.t[k].from,oa.t[k].to};end(&C,0,1u<<oa.t[k].layer,shp(&C,q,2,oa.t[k].width/2,false));}
   for(uint32_t k=0;k<nv;++k){CpGeomShape h=shp(&C,&oa.v[k].at,1,A.r.via_size/2,false);end(&C,0,(1u<<A.s.layer_count)-1,h);h.radius=(A.r.via_drill+1)/2;item(&C,CP_ROUTE_HOLE,1,(1u<<A.s.layer_count)-1,h,0);}
   for(uint32_t k=0;k<E+nt+nv;++k){uint32_t f=fnd(k),j=0;while(j<m&&ids[j]!=f)++j;if(j==m)ids[m++]=f;C.en[k].group=j;}
   for(uint32_t g=0;g<m;++g){uint64_t o=((m==64?0:(1ull<<m))-1)&~(1ull<<g);if(way(&C,1ull<<g,o)){++w;++bad_[oa.r.reason];printf("LEFT seed %llu: %s missing=%u, but set %u of %u has a way with 36 um more\n",(unsigned long long)i,RE[oa.r.reason],oa.r.missing,g,m);if(d)dumps(&A,&oa);break;}}
   fflush(stdout);}
 printf("SUM scenes=%u partial=%u wrong=%u |",n,p,w);for(int i=0;i<9;++i)if(re[i])printf(" %s=%u",RE[i],re[i]);puts("");return 0;}
