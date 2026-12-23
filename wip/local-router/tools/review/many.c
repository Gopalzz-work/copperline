#define _POSIX_C_SOURCE 200809L
#include <time.h>
#include "route.h"
#include <stdio.h>
#include <stdlib.h>
#define MM 1000000
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
static uint64_t mem[CP_ROUTE_MEMORY/8];static CpBoardPoint pts[1100000];static uint32_t np;static CpRouteItem it[131072];static CpRouteEnd en[2048];static CpRouteTrack t[4096];static CpRouteVia v[512];
static const char*const RE[]={"NONE","BAD_INPUT","TOO_LARGE","END_CLOSED","NO_WAY","REGION","WORK_LIMIT","CHECK_FAILED","NO_LAYER"};
int main(int argc,char**argv){(void)argc;uint32_t n=(uint32_t)atoi(argv[1]);uint32_t layers=(uint32_t)atoi(argv[2]);int groups=atoi(argv[3]);int big=atoi(argv[4]);
  uint32_t all=(1u<<layers)-1;CpRouteScene s={it,0,en,0,layers,{{0,0},{100*MM,100*MM}}};CpRouteRule r={1,200000,100000,100000,600000,300000,200000,250000,all};
  srand(1);
  for(uint32_t i=0;i<n;++i){int32_t x=rand()%(95*MM),y=rand()%(95*MM);CpBoardPoint*q=&pts[np];np+=4;int32_t a=big?40*MM:200000;q[0]=(CpBoardPoint){x,y};q[1]=(CpBoardPoint){x+a>100*MM?100*MM:x+a,y};q[2]=(CpBoardPoint){q[1].x,y+a>100*MM?100*MM:y+a};q[3]=(CpBoardPoint){x,q[2].y};it[s.item_count++]=(CpRouteItem){CP_ROUTE_COPPER,big?all:1u<<(rand()%layers),5,i,{q,4,0,true},100000,true,true};}
  for(int g=0;g<groups;++g){CpBoardPoint*c=&pts[np++];*c=(CpBoardPoint){rand()%(100*MM),rand()%(100*MM)};en[s.end_count++]=(CpRouteEnd){{c,1,100000,false},all,(uint32_t)g};}
  CpRouteMemory m={mem,sizeof mem};CpRouteResult o={.tracks=t,.track_capacity=4096,.vias=v,.via_capacity=512};
  double a=now();cp_route_connect(&s,&r,&m,&o);a=now()-a;
  printf("items=%u layers=%u groups=%d big=%d: %.2f s outcome %d %s step=%d missing=%u searched=%llu\n",n,layers,groups,big,a,o.outcome,RE[o.reason],o.step,o.missing,(unsigned long long)o.searched);return 0;}
