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
 const CpDsnJob*j=&b.job;FILE*o=fopen(v[3],"w");
 CpSesItem*it=malloc((j->copper_count+j->plane_count+j->wire_count+j->via_count+1u)*sizeof*it);uint32_t cap=j->copper_count+j->plane_count+j->wire_count+j->via_count;
 uint32_t*ord=malloc(4u*(cap+1));uint32_t*op=malloc(4u*(j->net_count+1));CpSesWork sw={it,ord,cap,op,j->net_count};CpSesResult sr;
 CpError e2;bool cnt=cp_ses_count(j,&sw,&sr,&e2);
 fprintf(o,"{\"count_ok\":%s,\"count_reason\":\"%s\",\"unrouted\":%u,\"by_zones\":%u,\"nets_ex\":%u,\"skipped\":%u,\"left_out_zones\":%u,",cnt?"true":"false",cnt?"":e2.reason,sr.unrouted,sr.by_zones,sr.nets,sr.skipped_nets,b.left_out_zones);
 fprintf(o,"\"open\":[");for(uint32_t i=0;i<j->net_count;i++)fprintf(o,"%s%u",i?",":"",cnt?op[i]:0);
 fprintf(o,"],\"edge\":%d,\"hole\":%d,\"h2h\":%d,\"routed_layers\":%llu,\"layers\":[",j->edge_clearance,j->hole_clearance,j->hole_to_hole,(unsigned long long)j->routed_layers.bits[0]);
 for(uint32_t i=0;i<j->layer_count;i++)fprintf(o,"%s\"%.*s\"",i?",":"",(int)idx.layers[i].name.len,idx.text+idx.layers[i].name.start);
 fprintf(o,"],\"nets\":[");
 for(uint32_t i=0;i<j->net_count;i++){char nm[4096]="";if(i<idx.net_count)cp_board_text_copy(&idx,idx.nets[i].name,nm,sizeof nm);const CpDsnClass*k=&j->classes[j->nets[i].net_class];
  fprintf(o,"%s{\"name\":\"",i?",":"");for(char*q=nm;*q;q++){if(*q=='"'||*q=='\\')fputc('\\',o);if((unsigned char)*q<32)fprintf(o,"\\u%04x",*q);else fputc(*q,o);}
  fprintf(o,"\",\"use\":%d,\"width\":%d,\"clr\":%d,\"routed\":%s,\"via\":%d,\"drill\":%d}",b.uses[i],k->width,k->clearance,k->routed?"true":"false",k->via!=CP_BOARD_NONE?j->via_types[k->via].size:-1,k->via!=CP_BOARD_NONE?b.drills[k->via]:-1);}
 fprintf(o,"],\"default_clr\":%d,\"pads\":[",j->classes[j->default_class].clearance);
 for(uint32_t i=0;i<j->pad_count;i++){const CpDsnPad*q=&j->pads[i];fprintf(o,"%s{\"net\":%d,\"pos\":[%d,%d],\"clr\":%d,\"nz\":%d,\"copper\":[",i?",":"",(int)q->net,q->position.x,q->position.y,q->clearance,q->no_zone);
  for(uint32_t k=0;k<q->copper_count;k++){const CpDsnCopper*u=&j->copper[q->first_copper+k];fprintf(o,"%s{\"l\":%llu,\"w\":%d,\"f\":%d,\"p\":",k?",":"",(unsigned long long)u->layers.bits[0],u->shape.width,u->shape.filled);pts(o,j,u->shape.first_point,u->shape.point_count);fprintf(o,"}");}
  fprintf(o,"]}");}
 fprintf(o,"],\"wires\":[");for(uint32_t i=0;i<j->wire_count;i++){const CpDsnWire*q=&j->wires[i];fprintf(o,"%s{\"net\":%u,\"l\":%u,\"w\":%d,\"lock\":%d,\"p\":[[%d,%d],[%d,%d]]}",i?",":"",q->net,q->layer,q->width,q->locked,q->ends[0].x,q->ends[0].y,q->ends[1].x,q->ends[1].y);}
 fprintf(o,"],\"vias\":[");for(uint32_t i=0;i<j->via_count;i++){const CpDsnVia*q=&j->vias[i];fprintf(o,"%s{\"net\":%u,\"size\":%d,\"l\":%llu,\"lock\":%d,\"p\":[%d,%d]}",i?",":"",q->net,j->via_types[q->type].size,(unsigned long long)j->via_types[q->type].layers.bits[0],q->locked,q->position.x,q->position.y);}
 fprintf(o,"],\"areas\":[");for(uint32_t i=0;i<j->keepout_count;i++){const CpDsnKeepout*q=&j->keepouts[i];fprintf(o,"%s{\"l\":%llu,\"t\":%d,\"v\":%d,\"clr\":%d,\"w\":%d,\"f\":%d,\"p\":",i?",":"",(unsigned long long)q->layers.bits[0],q->tracks,q->vias,q->clearance,q->shape.width,q->shape.filled);pts(o,j,q->shape.first_point,q->shape.point_count);fprintf(o,"}");}
 fprintf(o,"],\"contours\":[");for(uint32_t i=0;i<j->contour_count;i++){fprintf(o,"%s{\"hole\":%d,\"p\":",i?",":"",j->contours[i].hole);pts(o,j,j->contours[i].first_point,j->contours[i].point_count);fprintf(o,"}");}
 fprintf(o,"],\"kept_tracks\":[");for(uint32_t i=0;i<idx.counts.tracks;i++)fprintf(o,"%s%d",i?",":"",b.kept_tracks[i]);
 fprintf(o,"],\"kept_vias\":[");for(uint32_t i=0;i<idx.counts.vias;i++)fprintf(o,"%s%d",i?",":"",b.kept_vias[i]);
 fprintf(o,"]}\n");fclose(o);
 if(c>6){size_t dc=512u<<20;char*d=malloc(dc);CpText tx;cp_text_init(&tx,d,dc);size_t lc=j->net_count+2u*(size_t)j->pad_count;uint32_t*l=malloc(4*(lc+1));CpDsnWork wk={l,lc};if(!cp_dsn_write(j,&wk,&tx,&e)){printf("WRITE %s\n",e.reason);return 5;}FILE*g=fopen(v[6],"w");fputs(d,g);fclose(g);}
 printf("OK\n");return 0;}
