#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "board.h"
#include "board_workspace.h"
#include "dsn_board.h"
#include "dsn_build.h"
#include "dsn_write.h"
#include "ses_check.h"
#include "ses_read.h"
#include "text.h"
#include "freerouting_run.h"
static CpBoardIndex idx; static CpDsnRules rules; static CpDsnBoard b; static CpError e;
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec/1e9;}
static char*slurp(const char*p,size_t*n){FILE*f=fopen(p,"rb");if(!f){*n=0;return calloc(1,1);}fseek(f,0,2);*n=(size_t)ftell(f);rewind(f);char*d=malloc(*n+1);if(fread(d,1,*n,f)!=*n)exit(9);fclose(f);return d;}
static void pts(FILE*o,const CpDsnJob*j,uint32_t f,uint32_t n){fprintf(o,"[");for(uint32_t i=0;i<n;i++)fprintf(o,"%s[%d,%d]",i?",":"",j->points[f+i].x,j->points[f+i].y);fprintf(o,"]");}
int main(int c,char**v){ /* dump board pro out.json [keep] [mem MiB] */
 CpBoardWorkspace w={0};CpBoardInfo info;size_t n;double t0=now();
 if(!cp_board_workspace_open_indexed(&w,v[1],CP_BOARD_EDIT_SLACK,&e)||!cp_board_read(w.data,w.len,NULL,&info,&e)||!cp_board_index_build(&idx,&w,&e)){printf("INDEX %s %s\n",e.reason,e.message);return 2;}
 double t1=now();
 char*p=slurp(v[2],&n);
 if(!cp_dsn_rules_read(&rules,p,n,&e)){printf("RULES %s %s\n",e.reason,e.message);return 3;}
 size_t ms=(c>5?(size_t)atoi(v[5]):256)<<20;void*m=malloc(ms);CpDsnMemory mem={m,ms};
 CpDsnBoardRequest r={NULL,{{0,0}},c>4&&atoi(v[4])};
 bool ok=cp_dsn_board_job(&idx,&rules,&r,&mem,&b,&e);
 double t2=now();
 if(getenv("TIMES"))fprintf(stderr,"index %.2f job %.2f\n",t1-t0,t2-t1);
 if(!ok){printf("JOB %s %s\n",e.reason,e.message);return 4;}

 const CpDsnJob*j=&b.job; enum{K=2000000};
 static CpRouterStorage st;static CpRouterReport rp; st.text=malloc(512u<<20);st.text_capacity=512u<<20;st.log=malloc(1u<<20);st.log_capacity=1u<<20;
 st.links.links=malloc(4*K);st.links.capacity=K;st.work.items=malloc(K*sizeof(CpSesItem));st.work.order=malloc(4*K);st.work.item_capacity=K;st.work.open=malloc(4*K);st.work.open_capacity=K;
 st.session.wires=malloc(K*sizeof(CpSesWire));st.session.wire_capacity=K;st.session.vias=malloc(K*sizeof(CpSesVia));st.session.via_capacity=K;st.session.components=malloc(K);st.session.component_capacity=K;
 CpRouterRequest rq={"/tmp/fr-real.sh",v[6],(unsigned)atoi(v[7])};
 bool good=cp_freerouting_route(j,&rq,&st,&rp,&e);
 printf("%s outcome %d reason %s net %u line %u | conn %u unrouted %u byz %u nets %u skipped %u outside %u zonetracks %u wires %u vias %u ms %llu\n",good?"ROUTED":"FAILED",rp.outcome,good?"":e.reason,st.session.net,st.session.line,rp.copper.connections,rp.copper.unrouted,rp.copper.by_zones,rp.copper.nets,rp.copper.skipped_nets,rp.copper.outside,rp.copper.zone_tracks,rp.copper.wires,rp.copper.vias,(unsigned long long)rp.router_ms);
 if(!good){printf("%.300s\n",st.log);return 6;}
 FILE*o=fopen(v[3],"w");fprintf(o,"{\"outcome\":%d,\"kt\":[",rp.outcome);for(uint32_t i=0;i<idx.counts.tracks;i++)fprintf(o,"%s%d",i?",":"",b.kept_tracks[i]);fprintf(o,"],\"kv\":[");for(uint32_t i=0;i<idx.counts.vias;i++)fprintf(o,"%s%d",i?",":"",b.kept_vias[i]);
 fprintf(o,"],\"open\":[");for(uint32_t i=0;i<j->net_count;i++)fprintf(o,"%s%u",i?",":"",st.work.open[i]);
 fprintf(o,"],\"w\":[");int f=1;for(uint32_t i=0;i<st.session.wire_count;i++){CpSesWire*w=&st.session.wires[i];if(w->added){fprintf(o,"%s[%u,%u,%d,%d,%d,%d,%d]",f?"":",",w->net,w->layer,w->width,w->ends[0].x,w->ends[0].y,w->ends[1].x,w->ends[1].y);f=0;}}
 fprintf(o,"],\"v\":[");f=1;for(uint32_t i=0;i<st.session.via_count;i++){CpSesVia*w=&st.session.vias[i];if(w->added){fprintf(o,"%s[%u,%d,%d,%d,%d,%llu]",f?"":",",w->net,j->via_types[w->type].size,b.drills[w->type],w->position.x,w->position.y,(unsigned long long)j->via_types[w->type].layers.bits[0]);f=0;}}
 fprintf(o,"]}\n");fclose(o);return 0;}
