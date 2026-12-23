#include "fz.h"
static int32_t OX,OY,SZ;static bool small;
static int32_t odd(int32_t a,int32_t b){int32_t v=rr(a,b);return rn(3)?v/UM*UM:v;}
static CpBoardPoint any(void){int32_t g=rn(3)==0?1:(rn(2)?25*UM:100*UM);return P(OX+rr(0,SZ)/g*g,OY+rr(0,SZ)/g*g);}
static CpBoardPoint near_(CpBoardPoint c,int32_t d){int32_t x=c.x+rr(-d,d),y=c.y+rr(-d,d);if(x<OX)x=OX;if(y<OY)y=OY;if(x>OX+SZ)x=OX+SZ;if(y>OY+SZ)y=OY+SZ;return P(x,y);}
static CpGeomShape shape(Sc*s,CpBoardPoint c,int32_t size,bool area){
  CpBoardPoint q[24];uint32_t k=rn(area?3:6);
  if(k==0){int32_t a=odd(size/6+1,size),b=odd(size/6+1,size);q[0]=P(c.x-a,c.y-b);q[1]=P(c.x+a,c.y-b);q[2]=P(c.x+a,c.y+b);q[3]=P(c.x-a,c.y+b);if(rn(2)){CpBoardPoint t=q[1];q[1]=q[3];q[3]=t;}return shp(s,q,4,rn(3)?0:odd(0,size/4),true);}
  if(k==1){ /* star-shaped polygon */ uint32_t n=3+rn(12);double a=0;for(uint32_t i=0;i<n;++i){a=6.283185307*(i+0.1+0.8*rn(1000)/1000.0)/n;double d=size*(0.25+0.75*rn(1000)/1000.0);q[i]=P(c.x+(int32_t)(d*cos(a)),c.y+(int32_t)(d*sin(a)));}return shp(s,q,n,rn(4)?0:odd(0,size/6),true);}
  if(k==2){ /* L or U */int32_t a=size,b=size/3+1;q[0]=P(c.x-a,c.y-a);q[1]=P(c.x+a,c.y-a);q[2]=P(c.x+a,c.y-a+b);q[3]=P(c.x-a+b,c.y-a+b);q[4]=P(c.x-a+b,c.y+a);q[5]=P(c.x-a,c.y+a);return shp(s,q,6,0,true);}
  if(k==3){q[0]=c;return shp(s,q,1,odd(size/6,size/2+1),false);}
  if(k==4){q[0]=c;q[1]=near_(c,3*size);return shp(s,q,2,odd(50*UM,200*UM),false);}
  uint32_t n=3+rn(5);q[0]=c;for(uint32_t i=1;i<n;++i)q[i]=near_(q[i-1],2*size);return shp(s,q,n,odd(0,150*UM),false);}
static void clampshape(const Sc*s,CpGeomShape*h){CpBoardPoint*q=(CpBoardPoint*)(uintptr_t)h->points;(void)s;int32_t L=1000000000-h->radius;for(uint32_t i=0;i<h->count;++i){if(q[i].x>L)q[i].x=L;if(q[i].x<-L)q[i].x=-L;if(q[i].y>L)q[i].y=L;if(q[i].y<-L)q[i].y=-L;}}
static void make(Sc*s,uint64_t seed,int mode){
  st=seed*0x2545F4914F6CDD1Dull+0x1234567;for(int i=0;i<4;++i)(void)rn(2);
  s->np=0;SZ=(small?rr(2,4):rr(3,12))*MM+(rn(2)?rr(0,99999):0);int c=(int)rn(6);
  OX=c==0?-980000000:(c==1?980000000-SZ:rr(-50*MM,50*MM));OY=c==0||c==2?980000000-SZ:(c==1?-980000000:rr(-50*MM,50*MM));
  uint32_t L=1+rn(4);uint32_t all=(1u<<L)-1;
  s->s=(CpRouteScene){s->it,0,s->en,0,L,{{OX,OY},{OX+SZ,OY+SZ}}};
  CpRouteRule*r=&s->r;*r=(CpRouteRule){0};r->net=1;r->min_width=rn(12)?odd(80*UM,250*UM):rr(1,20*UM);r->width=rn(2)?r->min_width:r->min_width+odd(0,300*UM);r->clearance=rn(10)?odd(80*UM,250*UM):rr(0,5);
  if(rn(4)){r->via_size=odd(300*UM,700*UM);r->via_drill=r->via_size/2+(int32_t)rn(3);r->hole_clearance=odd(0,400*UM);r->hole_to_hole=odd(0,500*UM);}
  r->layers=all;if(rn(4)==0){r->layers=1+rn(all);}
  uint32_t G=2+rn(3),n=mode==2?rn(12):8+rn(50);
  /* maze walls */
  if(rn(3)==0){uint32_t w=1+rn(4);for(uint32_t i=0;i<w;++i){int32_t x=OX+rr(SZ/5,SZ*4/5);int32_t gap=OY+rr(0,SZ);int32_t half=(r->min_width/2+r->clearance+rr(0,60*UM));uint32_t lay=rn(2)?all:1+rn(all);bool v=rn(2);
      CpBoardPoint q[4]={P(x,OY),P(x+200*UM,OY),P(x+200*UM,gap-half),P(x,gap-half)};if(gap-half<=OY)continue;if(v)for(int k=0;k<4;++k){int32_t t=q[k].x-OX;q[k].x=q[k].y-OY+OX;q[k].y=t+OY;}
      CpGeomShape h=shp(s,q,4,0,true);clampshape(s,&h);item(s,CP_ROUTE_COPPER,7,lay,h,0);
      CpBoardPoint z[4]={P(x,gap+half),P(x+200*UM,gap+half),P(x+200*UM,OY+SZ),P(x,OY+SZ)};if(gap+half>=OY+SZ)continue;if(v)for(int k=0;k<4;++k){int32_t t=z[k].x-OX;z[k].x=z[k].y-OY+OX;z[k].y=t+OY;}
      h=shp(s,z,4,0,true);clampshape(s,&h);item(s,CP_ROUTE_COPPER,7,lay,h,0);}}
  for(uint32_t i=0;i<n;++i){CpGeomShape h=shape(s,any(),odd(100*UM,1200*UM),false);clampshape(s,&h);uint32_t k=rn(12);uint32_t lay=rn(3)?1u<<rn(L):1+rn(all);
    CpRouteItem*m=item(s,k<8?CP_ROUTE_COPPER:(k==8?CP_ROUTE_HOLE:(k==9?CP_ROUTE_EDGE:CP_ROUTE_AREA)),k<8&&rn(12)==0?CP_BOARD_NONE:(k==8&&rn(3)==0?1:2+rn(5)),lay,h,odd(0,300*UM));
    if(k>=10){m->no_tracks=rn(3)!=0;m->no_vias=rn(3)!=0;if(small){m->no_tracks=true;m->no_vias=rn(3)==0;}m->net=rn(4)?CP_BOARD_NONE:1;}}
  for(uint32_t g=0;g<G;++g){uint32_t c2=1+rn(3);CpBoardPoint base=any();for(uint32_t i=0;i<c2;++i){uint32_t lay=rn(3)?1u<<rn(L):1+rn(all);uint32_t k=rn(5);CpBoardPoint at=rn(2)?near_(base,600*UM):any();CpGeomShape h;
      if(k<2){int32_t rad=odd(75*UM,400*UM);h=shp(s,&at,1,rad,false);clampshape(s,&h);}
      else if(k==2){CpBoardPoint q[2]={at,near_(at,3*MM)};if(rn(2))q[1].x=q[0].x;h=shp(s,q,2,odd(50*UM,200*UM),false);clampshape(s,&h);}
      else {h=shape(s,at,odd(150*UM,1500*UM),true);clampshape(s,&h);}
      end(s,g,lay,h);if(rn(2))item(s,CP_ROUTE_COPPER,1,lay,h,200*UM);}}
}
/* the caller gives ends that overlap the same group: re-seat ends of other groups that overlap */
static bool ov(const CpRouteEnd*a,const CpRouteEnd*b){if(!(a->layers&b->layers))return false;const CpGeomShape*x=&a->shape,*y=&b->shape;double m=1e30;uint32_t n=x->filled?x->count:(x->count>1?x->count-1:1);for(uint32_t i=0;i<n;++i){double d=raw(x->points[i],x->points[(i+1)%x->count],y);m=d<m?d:m;}if(x->filled&&in(y->points[0],x))m=-1;return m-x->radius<=1.0;}
static void merge(Sc*s){uint32_t n=s->s.end_count;bool c=true;while(c){c=false;for(uint32_t i=0;i<n;++i)for(uint32_t k=0;k<i;++k)if(s->en[i].group!=s->en[k].group&&ov(&s->en[i],&s->en[k])){uint32_t o=s->en[i].group,t=s->en[k].group;for(uint32_t j=0;j<n;++j)if(s->en[j].group==o)s->en[j].group=t;c=true;}}}
