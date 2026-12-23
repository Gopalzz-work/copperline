#include "board.h"
#include "board_workspace.h"
#include "dsn_board.h"
#include "dsn_build.h"
#include "dsn_write.h"
#include "freerouting_run.h"
#include "text.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static CpBoardIndex ix; static CpDsnRules rules; static CpDsnBoard bd; static CpError er;
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
static int bad(const char*w){printf("REFUSED %s: %s: %s\n",w,er.reason,er.message);return 3;}
static char *slurp(const char*p,size_t*n){FILE*f=fopen(p,"rb");if(!f){*n=0;return calloc(1,1);}fseek(f,0,SEEK_END);*n=ftell(f);rewind(f);char*b=malloc(*n+1);if(fread(b,1,*n,f)!=*n)abort();b[*n]=0;fclose(f);return b;}
static void nm(char*o,int32_t v){sprintf(o,"%.6f",v/1e6);}
static const char*lname(uint32_t l){static char b[64];cp_board_text_copy(&ix,ix.layers[l].name,b,sizeof b);return b;}
/* tool mode board pro [out] [timeout] ; mode: job dsn count route ; env KEEP=1 RES=netname */
int main(int c,char**v){
  setvbuf(stdout,NULL,_IOLBF,0);
  const char*mode=v[1]; CpBoardWorkspace ws={0}; cp_error_clear(&er);
  if(!cp_board_workspace_open_indexed(&ws,v[2],0,&er))return bad("open");
  static CpBoardInfo info; cp_board_info_init(&info);
  if(!cp_board_read(ws.data,ws.len,NULL,&info,&er))return bad("read");
  if(!cp_board_index_build(&ix,&ws,&er))return bad("index");
  size_t n;char*pro=slurp(v[3],&n);
  if(!cp_dsn_rules_read(&rules,pro,n,&er))return bad("rules");
  CpDsnBoardRequest rq={NULL,{{0,0}},getenv("KEEP")!=NULL};
  bool*rv=calloc(ix.net_count+1,1); if(getenv("RES")){uint32_t k=cp_board_net_find(&ix,getenv("RES"));if(k!=CP_BOARD_NONE)rv[k]=true;} rq.reserved=rv;
  size_t msz=1024u*1024u*1024u;CpDsnMemory mem={malloc(msz),msz};
  double t=now();
  bool ok=cp_dsn_board_job(&ix,&rules,&rq,&mem,&bd,&er);
  printf("job_s %.3f\n",now()-t);
  if(!ok)return bad("job");
  const CpDsnJob*j=&bd.job;
  printf("nets %u routed %u left_zones %u pads %u wires %u vias %u areas %u contours %u planes %u edge %d mem %zu\n",ix.net_count,bd.routed_nets,bd.left_out_zones,j->pad_count,j->wire_count,j->via_count,j->keepout_count,j->contour_count,j->plane_count,j->edge_clearance,bd.memory_used);
  char nb[4096];
  if(getenv("V"))for(uint32_t i=0;i<=ix.net_count;i++){if(i<ix.net_count)cp_board_text_copy(&ix,ix.nets[i].name,nb,sizeof nb);else strcpy(nb,"-none-");const CpDsnClass*k=&j->classes[j->nets[i].net_class];printf("net %u '%s' use %d w %d c %d via %d drill %d\n",i,nb,bd.uses[i],k->width,k->clearance,k->via==CP_BOARD_NONE?-1:j->via_types[k->via].size,k->via==CP_BOARD_NONE?-1:bd.drills[k->via]);}
  if(getenv("V")){for(uint32_t i=0;i<j->pad_count;i++)printf("pad %u net %d clr %d nozone %d pos %d %d copper %u\n",i,(int)j->pads[i].net,j->pads[i].clearance,j->pads[i].no_zone,j->pads[i].position.x,j->pads[i].position.y,j->pads[i].copper_count);
   if(getenv("G"))for(uint32_t i=0;i<j->pad_count;i++)for(uint32_t k=0;k<j->pads[i].copper_count;k++){const CpDsnCopper*q=&j->copper[j->pads[i].first_copper+k];printf("cu %u layers %llx hole %d w %d pts",i,(unsigned long long)q->layers.bits[0],q->hole_only,q->shape.width);for(uint32_t z=0;z<q->shape.point_count;z++)printf(" %d,%d",j->points[q->shape.first_point+z].x,j->points[q->shape.first_point+z].y);printf("\n");}
   for(uint32_t i=0;i<j->keepout_count;i++){const CpDsnKeepout*k=&j->keepouts[i];printf("area %u layers %llx t%d v%d clr %d w %d pts",i,(unsigned long long)k->layers.bits[0],k->tracks,k->vias,k->clearance,k->shape.width);for(uint32_t q=0;q<k->shape.point_count&&q<8;q++)printf(" %d,%d",j->points[k->shape.first_point+q].x,j->points[k->shape.first_point+q].y);printf("\n");}}
  size_t tcap=300u<<20;
  uint32_t lk=j->net_count+2*j->pad_count+8;
  if(!strcmp(mode,"job"))return 0;
  if(!strcmp(mode,"dsn")){CpText o;char*b=malloc(tcap);cp_text_init(&o,b,tcap);CpDsnWork w={calloc(lk,4),lk};if(!cp_dsn_write(j,&w,&o,&er))return bad("write");FILE*f=fopen(v[4],"wb");fwrite(o.data,1,o.len,f);fclose(f);return 0;}
  uint32_t cap=j->copper_count+j->plane_count+j->wire_count+j->via_count+400000;
  CpSesWork w={calloc(cap,sizeof(CpSesItem)),calloc(cap,4),cap,calloc(j->net_count+1,4),j->net_count+1};
  if(!strcmp(mode,"count")){CpSesResult r;t=now();ok=cp_ses_count(j,&w,&r,&er);printf("count_s %.3f\n",now()-t);if(!ok)return bad("count");printf("connections %u by_zones %u nets %u skipped %u\n",r.connections,r.by_zones,r.nets,r.skipped_nets);return 0;}
  /* route */
  CpRouterStorage st={0};st.text=malloc(tcap);st.text_capacity=tcap;st.log=malloc(1<<20);st.log_capacity=1<<20;st.links.links=calloc(lk,4);st.links.capacity=lk;st.work=w;
  st.session.wires=calloc(200000,sizeof(CpSesWire));st.session.wire_capacity=200000;st.session.vias=calloc(200000,sizeof(CpSesVia));st.session.via_capacity=200000;st.session.components=calloc(j->component_count+1,1);st.session.component_capacity=j->component_count+1;
  char dir[]="/tmp/w5/n/w/XXXXXX";if(!mkdtemp(dir))return 9;
  CpRouterRequest rr={getenv("ROUTER")?getenv("ROUTER"):"/tmp/fr-real.sh",dir,c>5?(unsigned)atoi(v[5]):60000u};
  CpRouterReport rp;ok=cp_freerouting_route(j,&rr,&st,&rp,&er);
  char cmd[200];sprintf(cmd,"rmdir %s",dir);(void)!system(cmd);
  printf("outcome %d wires %u vias %u connections %u unrouted %u by_zones %u nets %u skipped %u outside %u zone_tracks %u router_ms %llu engine_ms %llu stopped %d\n",rp.outcome,rp.copper.wires,rp.copper.vias,rp.copper.connections,rp.copper.unrouted,rp.copper.by_zones,rp.copper.nets,rp.copper.skipped_nets,rp.copper.outside,rp.copper.zone_tracks,(unsigned long long)rp.router_ms,(unsigned long long)rp.engine_ms,rp.stopped);
  if(!ok){printf("line %u net %d\n",st.session.line,(int)st.session.net);bad("route");if(!getenv("RAW"))return 3;rp.outcome=3;while(st.session.wires[st.session.wire_count].width)st.session.wire_count++;while(st.session.vias[st.session.via_count].line)st.session.via_count++;}
  char*mark=calloc(ws.len+1,1);
  if(rp.outcome!=CP_ROUTER_NOTHING){
   for(uint32_t i=0;i<ix.counts.tracks;i++)if(!bd.kept_tracks[i])memset(mark+ix.tracks[i].source.start,1,ix.tracks[i].source.end-ix.tracks[i].source.start);
   for(uint32_t i=0;i<ix.counts.vias;i++)if(!bd.kept_vias[i])memset(mark+ix.vias[i].source.start,1,ix.vias[i].source.end-ix.vias[i].source.start);}
  FILE*f=fopen(v[4],"wb");size_t e=ws.len;while(e&&ws.data[e-1]!=')')e--;e--;
  for(size_t i=0;i<e;i++)if(!mark[i])fputc(ws.data[i],f);
  char a[4][32];
  if(rp.outcome!=CP_ROUTER_NOTHING){for(uint32_t i=0;i<st.session.wire_count;i++){CpSesWire*q=&st.session.wires[i];if(!q->added)continue;nm(a[0],q->ends[0].x);nm(a[1],q->ends[0].y);nm(a[2],q->ends[1].x);nm(a[3],q->ends[1].y);cp_board_text_copy(&ix,ix.nets[q->net].name,nb,sizeof nb);fprintf(f,"\n(segment (start %s %s) (end %s %s) (width %.6f) (layer \"%s\") (net \"%s\"))",a[0],a[1],a[2],a[3],q->width/1e6,lname(q->layer),nb);}
  for(uint32_t i=0;i<st.session.via_count;i++){CpSesVia*q=&st.session.vias[i];if(!q->added)continue;nm(a[0],q->position.x);nm(a[1],q->position.y);cp_board_text_copy(&ix,ix.nets[q->net].name,nb,sizeof nb);uint64_t L=j->via_types[q->type].layers.bits[0];uint32_t lo=0,hi=0;while(!(L>>lo&1))lo++;for(uint32_t z=0;z<j->layer_count;z++)if(L>>z&1)hi=z;char l1[64];strcpy(l1,lname(lo));fprintf(f,"\n(via%s (at %s %s) (size %.6f) (drill %.6f) (layers \"%s\" \"%s\") (net \"%s\"))",(lo==0&&hi==j->layer_count-1)?"":(lo==0||hi==j->layer_count-1)?" blind":" buried",a[0],a[1],j->via_types[q->type].size/1e6,bd.drills[q->type]/1e6,l1,lname(hi),nb);}}
  fprintf(f,"\n)\n");fclose(f);return 0;}
