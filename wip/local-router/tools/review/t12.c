#define _POSIX_C_SOURCE 200809L
#include "common.h"
#include <time.h>
static double T0;static void tic(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);T0=t.tv_sec+t.tv_nsec*1e-9;}static void toc(void){double a=T0;tic();printf("      %.2f s searched=%llu\n",T0-a,(unsigned long long)board.result.searched);fflush(stdout);}
static void own(uint32_t g,int32_t x,int32_t y,uint32_t l){(void)add_pad(OWN,g,at(x,y),at(600*UM,600*UM),l);}
static void ring(int32_t x,int32_t y,uint32_t l){const int32_t a=700*UM,b=900*UM;(void)add_block(at(x-b,y-b),at(x+b,y-a),l);(void)add_block(at(x-b,y+a),at(x+b,y+b),l);(void)add_block(at(x-b,y-b),at(x-a,y+b),l);(void)add_block(at(x+a,y-b),at(x+b,y+b),l);}
int main(void){
  /* (8) odd drills */
  int badd=0,t2=0;for(int32_t dr=300000;dr<300001;++dr)for(int32_t hh=250000;hh<250004;++hh)for(int32_t vs=600000;vs<600001;++vs){board_start(20*MM,20*MM,2U);board.rule.via_drill=dr;board.rule.hole_to_hole=hh;board.rule.via_size=vs;own(0U,3*MM,10*MM,1U);own(1U,17*MM,10*MM+1,2U);own(2U,17*MM,10*MM-900*UM,1U);(void)add_block(at(8*MM,0),at(9*MM,20*MM),1U);(void)add_block(at(9500*UM,0),at(10500*UM,20*MM),2U);tic();route_board();toc();show("odd");dump();++t2;if(board.result.reason==CP_ROUTE_CHECK_FAILED||!result_is_correct()){++badd;show("odd");}}
  printf("(8) odd: %d of %d wrong\n",badd,t2);
return 0;}
