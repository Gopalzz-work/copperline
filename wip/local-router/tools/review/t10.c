#include "common.h"
static void own(uint32_t g,int32_t x,int32_t y,uint32_t l){(void)add_pad(OWN,g,at(x,y),at(600*UM,600*UM),l);}
static void ring(int32_t x,int32_t y,uint32_t l){const int32_t a=700*UM,b=900*UM;(void)add_block(at(x-b,y-b),at(x+b,y-a),l);(void)add_block(at(x-b,y+a),at(x+b,y+b),l);(void)add_block(at(x-b,y-b),at(x-a,y+b),l);(void)add_block(at(x+a,y-b),at(x+b,y+b),l);}
int main(void){
  int32_t far[]={20*MM,60*MM,100*MM,200*MM,290*MM};
  for(int i=0;i<5;++i){board_start(300*MM,300*MM,1U);own(0U,5*MM,5*MM,1U);ring(5*MM,5*MM,1U);own(1U,9*MM,5*MM,1U);own(1U,far[i]+9*MM>299*MM?299*MM:far[i]+9*MM,250*MM,1U);route_board();char n[60];snprintf(n,60,"(3) partner far %d mm",far[i]/MM);show(n);}
  for(int i=0;i<5;++i){board_start(300*MM,300*MM,1U);own(0U,5*MM,5*MM,1U);ring(5*MM,5*MM,1U);own(0U,far[i],far[i],1U);ring(far[i],far[i],1U);own(1U,9*MM,5*MM,1U);route_board();char n[60];snprintf(n,60,"(3b) own closed far %d mm",far[i]/MM);show(n);}
  /* (6) pads at the sides of the region, all four sides and corners */
  int bad=0,tot=0;for(int a=0;a<9;++a)for(int b=0;b<9;++b)for(int o=0;o<3;++o){if(a==b)continue;board_start(10*MM+o*13*UM+(o==2?1:0),10*MM+o*17*UM,1U);int32_t X=board.scene.region.max.x,Y=board.scene.region.max.y;int32_t xs[3]={0,X/2,X},ys[3]={0,Y/2,Y};
    CpBoardPoint p=at(xs[a%3],ys[a/3]),q=at(xs[b%3],ys[b/3]);add_end(0U,1U,shape_of(&p,1U,300*UM,false));add_end(1U,1U,shape_of(&q,1U,300*UM,false));route_board();++tot;if(board.outcome!=CP_ROUTE_COMPLETE||!result_is_correct()){++bad;show("side");}}
  printf("(6) side pads: %d of %d wrong\n",bad,tot);
  /* (7) long */
  for(int32_t d=100;d<=1900;d+=600){board_start(20*MM,20*MM,2U);board.scene.region=(CpBoardBox){{-1000*MM,-1000*MM},{1000*MM,1000*MM}};own(0U,-950*MM,0,1U);own(1U,-950*MM+d*MM,3*MM+7,2U);route_board();char n[60];snprintf(n,60,"(7) long %d mm",d);show(n);}
  /* (8) odd drills */
  int badd=0,t2=0;for(int32_t dr=300000;dr<300007;++dr)for(int32_t hh=250000;hh<250004;++hh)for(int32_t vs=600000;vs<600003;++vs){board_start(20*MM,20*MM,2U);board.rule.via_drill=dr;board.rule.hole_to_hole=hh;board.rule.via_size=vs;own(0U,3*MM,10*MM,1U);own(1U,17*MM,10*MM+1,2U);own(2U,17*MM,10*MM-900*UM,1U);(void)add_block(at(8*MM,0),at(9*MM,20*MM),1U);(void)add_block(at(9500*UM,0),at(10500*UM,20*MM),2U);route_board();++t2;if(board.result.reason==CP_ROUTE_CHECK_FAILED||!result_is_correct()){++badd;show("odd");}}
  printf("(8) odd: %d of %d wrong\n",badd,t2);
  /* region border */
  board_start(10*MM,10*MM,1U);own(0U,2*MM,1*MM,1U);own(1U,8*MM,1*MM,1U);(void)add_block(at(4*MM,300*UM),at(6*MM,10*MM),1U);route_board();show("way along the side of the region");dump();
  return 0;}
