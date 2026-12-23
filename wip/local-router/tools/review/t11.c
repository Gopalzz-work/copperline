#define _POSIX_C_SOURCE 200809L
#include "common.h"
#include <time.h>
static double T0;static void tic(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);T0=t.tv_sec+t.tv_nsec*1e-9;}static void toc(void){double a=T0;tic();printf("      %.2f s searched=%llu\n",T0-a,(unsigned long long)board.result.searched);fflush(stdout);}
static void own(uint32_t g,int32_t x,int32_t y,uint32_t l){(void)add_pad(OWN,g,at(x,y),at(600*UM,600*UM),l);}
static void ring(int32_t x,int32_t y,uint32_t l){const int32_t a=700*UM,b=900*UM;(void)add_block(at(x-b,y-b),at(x+b,y-a),l);(void)add_block(at(x-b,y+a),at(x+b,y+b),l);(void)add_block(at(x-b,y-b),at(x-a,y+b),l);(void)add_block(at(x+a,y-b),at(x+b,y+b),l);}
int main(void){
  int32_t far[]={20*MM,60*MM,100*MM,200*MM,290*MM};
  for(int i=0;i<5;++i){board_start(300*MM,300*MM,1U);own(0U,5*MM,5*MM,1U);ring(5*MM,5*MM,1U);own(1U,9*MM,5*MM,1U);own(1U,far[i]+9*MM>299*MM?299*MM:far[i]+9*MM,250*MM,1U);tic();route_board();toc();char n[60];snprintf(n,60,"(3) partner far %d mm",far[i]/MM);show(n);}
  for(int i=0;i<5;++i){board_start(300*MM,300*MM,1U);own(0U,5*MM,5*MM,1U);ring(5*MM,5*MM,1U);own(0U,far[i],far[i],1U);ring(far[i],far[i],1U);own(1U,9*MM,5*MM,1U);tic();route_board();toc();char n[60];snprintf(n,60,"(3b) own closed far %d mm",far[i]/MM);show(n);}
  /* (7) long */
  for(int32_t d=100;d<=1900;d+=600){board_start(20*MM,20*MM,2U);board.scene.region=(CpBoardBox){{-1000*MM,-1000*MM},{1000*MM,1000*MM}};own(0U,-950*MM,0,1U);own(1U,-950*MM+d*MM,3*MM+7,2U);tic();route_board();toc();char n[60];snprintf(n,60,"(7) long %d mm",d);show(n);}
return 0;}
