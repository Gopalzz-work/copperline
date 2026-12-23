#define _POSIX_C_SOURCE 200809L
#include <time.h>
#include "route.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
static uint64_t mem[CP_ROUTE_MEMORY/8];
static CpBoardPoint pts[1100000];static uint32_t np;static CpRouteItem it[131072];static CpRouteEnd en[2048];
static CpRouteTrack t[4096];static CpRouteVia v[512];
static const char*const RE[]={"NONE","BAD_INPUT","TOO_LARGE","END_CLOSED","NO_WAY","REGION","WORK_LIMIT","CHECK_FAILED","NO_LAYER"};
#define MM 1000000
/* A zone fill of another net on the inner layer/bottom, with n points, around the pads of a net. Pads are all closed on the top or need to go far. */
int main(int argc,char**argv){
  uint32_t zp=(uint32_t)atoi(argv[1]),pads=(uint32_t)atoi(argv[2]);bool closed=atoi(argv[3])!=0;(void)argc;
  CpRouteScene s={it,0,en,0,2,{{0,0},{100*MM,100*MM}}};CpRouteRule r={1,200000,200000,200000,600000,300000,200000,250000,3u};
  /* zone on layer 1: a comb like outline with zp points covering the board (radius 0) */
  CpBoardPoint*z=&pts[np];uint32_t teeth=zp/4;double pitch=100.0*MM/teeth;for(uint32_t i=0;i<teeth;++i){int32_t x=(int32_t)(i*pitch);int32_t x2=(int32_t)((i+0.5)*pitch);z[np++]=(CpBoardPoint){x,100000};z[np++]=(CpBoardPoint){x2,100000};z[np++]=(CpBoardPoint){x2,150000};z[np++]=(CpBoardPoint){(int32_t)((i+1)*pitch)-1,150000};}
  z[np++]=(CpBoardPoint){100*MM,99*MM};z[np++]=(CpBoardPoint){0,99*MM};
  it[s.item_count++]=(CpRouteItem){CP_ROUTE_COPPER,2u,5,0,{z,np,0,true},200000,true,true};
  for(uint32_t i=0;i<pads;++i){CpBoardPoint*c=&pts[np++];*c=(CpBoardPoint){48*MM+(int32_t)(i%20)*500000+137,48*MM+(int32_t)(i/20)*500000+91};en[s.end_count++]=(CpRouteEnd){{c,1,100000,false},1u,0};}
  CpBoardPoint*c=&pts[np++];*c=(CpBoardPoint){56*MM+closed*0,44*MM};en[s.end_count++]=(CpRouteEnd){{c,1,200000,false},1u,1};
  if(closed){CpBoardPoint*q=&pts[np];np+=5;q[0]=(CpBoardPoint){55*MM,43*MM};q[1]=(CpBoardPoint){57*MM,43*MM};q[2]=(CpBoardPoint){57*MM,45*MM};q[3]=(CpBoardPoint){55*MM,45*MM};q[4]=q[0];it[s.item_count++]=(CpRouteItem){CP_ROUTE_COPPER,1u,6,1,{q,5,100000,false},200000,true,true};}
  CpRouteMemory m={mem,sizeof mem};CpRouteResult o={.tracks=t,.track_capacity=4096,.vias=v,.via_capacity=512};
  double a=now();cp_route_connect(&s,&r,&m,&o);a=now()-a;
  printf("zone points=%u pads=%u closed=%d: %.3f s, outcome %d %s step=%d searched=%llu\n",zp,pads,closed,a,o.outcome,RE[o.reason],o.step,(unsigned long long)o.searched);return 0;}
