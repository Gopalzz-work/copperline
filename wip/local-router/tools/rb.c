/* route nets of a real board. rb board.kicad_pcb out.kicad_pcb mode [args]
 * mode: strip N seed : delete all tracks/vias of N random local nets (2..6 pads) and route them */
#include "route_board.h"
#include "route_board_move.h"
#include "board_workspace.h"
#include "board.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static CpBoardWorkspace ws; static CpBoardIndex idx; static CpDsnRules rules; static CpDsnBoard board;
static CpRouteBoard work; static CpError err; static CpBoardInfo info; static CpBoardBatch batch;
static CpRouteTrack tracks[4096]; static CpRouteVia vias[1024];
static CpBoardOp ops[16384]; static CpObjectSpec specs[16384]; static char text[1<<20];
static double now(void){struct timespec t; clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&t); return t.tv_sec*1e3+t.tv_nsec/1e6;}
static int die(const char*w){printf("ERR %s: %s: %s\n",w,err.reason,err.message);exit(2);}
static char *slurp(const char*p,size_t*n){FILE*f=fopen(p,"rb"); if(!f){*n=0;return NULL;} fseek(f,0,2); *n=(size_t)ftell(f); rewind(f); char*b=malloc(*n+1); if(fread(b,1,*n,f)!=*n)exit(3); b[*n]=0; fclose(f); return b;}
static int cmpd(const void*a,const void*b){double x=*(const double*)a,y=*(const double*)b;return x<y?-1:x>y;}
int main(int c,char**v){
  int want=c>3?atoi(v[3]):20; unsigned seed=c>4?(unsigned)atoi(v[4]):1; int through=c>5?atoi(v[5]):1; int maxpads=c>6?atoi(v[6]):6;
  double narrow=c>7?atof(v[7]):0; const char*only=c>8?v[8]:NULL;
  if(!cp_board_workspace_open_indexed(&ws,v[1],CP_BOARD_MAX_EDIT,&err)) die("open");
  if(!cp_board_read(ws.data,ws.len,NULL,&info,&err)) die("read");
  if(!cp_board_index_build(&idx,&ws,&err)) die("index");
  char pro[4096]; snprintf(pro,sizeof pro,"%s",v[1]); strcpy(strstr(pro,".kicad_pcb"),".kicad_pro"); size_t pn; char*pt=slurp(pro,&pn);
  if(!cp_dsn_rules_read(&rules,pt,pn,&err)) die("rules");
  /* choose nets */
  srand(seed); uint32_t *cand=malloc(sizeof(uint32_t)*(idx.net_count+1)); uint32_t nc=0;
  for(uint32_t i=0;i<idx.net_count;i++){ const CpBoardNet*n=&idx.nets[i]; char nm[4096]; cp_board_text_copy(&idx,n->name,nm,sizeof nm); if(only? strcmp(only,nm)==0 : (n->pad_count>=2&&n->pad_count<=(uint32_t)maxpads&&(n->track_count>0||getenv("ALL"))&&n->name.len>0)) cand[nc++]=i; }
  for(uint32_t i=nc;i>1;i--){uint32_t j=(uint32_t)rand()%i,t=cand[i-1];cand[i-1]=cand[j];cand[j]=t;}
  if((uint32_t)want<nc) nc=(uint32_t)want;
  char (*names)[4096]=malloc(4096*(nc+1)); static char uu[16384][40]; size_t no=0; size_t oldlen=0;
  for(uint32_t k=0;k<nc;k++){ const CpBoardNet*n=&idx.nets[cand[k]]; cp_board_text_copy(&idx,n->name,names[k],4096);
    size_t no0=no; for(uint32_t i=0;i<n->item_count;i++){ CpBoardRef r=idx.net_items[n->first_item+i]; if(r.kind!=CP_BOARD_KIND_TRACK&&r.kind!=CP_BOARD_KIND_VIA)continue; CpBoardFacts f; cp_board_facts(&idx,r,&f); if(no>=16384)break; cp_board_text_copy(&idx,f.source->uuid,uu[no],40); oldlen+=0; CpBoardOp o={0}; o.kind=CP_EDIT_DELETE;o.uuid=uu[no];ops[no++]=o;}
    static char*mm; if(!mm)mm=malloc(64<<20); cp_board_batch_init(&batch,mm,64<<20); CpBatchRequest q1={&ws,ws.hash,&info,ops+no0,no-no0,{pt,pn}}; if(no>no0&&!cp_board_batch_plan(&batch,&q1,&err)){no=no0; names[k][0]=0;} }
  { uint32_t w=0; for(uint32_t k=0;k<nc;k++) if(names[k][0]){ if(w!=k)memcpy(names[w],names[k],4096); w++; } nc=w; }
  char*mem=malloc(64<<20); cp_board_batch_init(&batch,mem,64<<20);
  if(no){ CpBatchRequest rq={&ws,ws.hash,&info,ops,no,{pt,pn}}; if(!cp_board_batch_plan(&batch,&rq,&err)) die("strip plan"); if(!cp_board_batch_apply(&batch,&ws,&info,&err)) die("strip apply");
    if(!cp_board_index_build(&idx,&ws,&err)) die("index2"); }
  char out0[4096]; snprintf(out0,sizeof out0,"%s.before.kicad_pcb",v[2]); FILE*f=fopen(out0,"wb"); fwrite(ws.data,1,ws.len,f); fclose(f);
  double t0=now(); CpDsnBoardRequest q={NULL,{{0,0}},true}; CpDsnMemory dm={malloc(256<<20),256<<20};
  if(!cp_dsn_board_job(&idx,&rules,&q,&dm,&board,&err)) die("job");
  double t1=now(); CpRouteBoardOptions op={8192,rules.minimums,0,0,(bool)through}; CpRouteMemory rm={malloc(256<<20),256<<20};
  if(!cp_route_board_open(&work,&idx,&rules,&board,&op,&rm,&err)) die("open route");
  double t2=now(); printf("job %.1f ms, open %.2f ms, items %u, memory %zu + %zu\n",t1-t0,t2-t1,work.item_count,board.memory_used,work.memory_used);
  CpRouteMemory sm={malloc(CP_ROUTE_MEMORY),CP_ROUTE_MEMORY}; double*ms=malloc(sizeof(double)*(nc+1)); int nm=0,comp=0,part=0,ref=0;
  static const char*why[]={"none","bad","large","end_closed","no_way","region","work","CHECK","no_layer"};
  if(getenv("MOVE")){ CpRouteTask*ts=calloc(nc+1,sizeof*ts); uint32_t n=0; for(uint32_t k=0;k<nc;k++){uint32_t id=cp_board_net_find(&idx,names[k]); if(id==CP_BOARD_NONE)continue; ts[n].net.net=id; if(narrow>0)ts[n].net.min_width=(int32_t)(narrow*1e6); n++;}
    static CpRouteResult r; r.tracks=tracks;r.track_capacity=4096;r.vias=vias;r.via_capacity=1024; CpRouteTasks q2={ts,n,&sm,&r,malloc(8192*sizeof(CpRouteNew)),8192}; double a=now(); uint32_t miss=cp_route_board_nets(&work,&q2); double b=now(); uint32_t mv=0; for(uint32_t i=0;i<n;i++){ mv+=ts[i].moved; if(ts[i].outcome==CP_ROUTE_COMPLETE)comp++;else if(ts[i].outcome==CP_ROUTE_PARTIAL)part++;else ref++; }
    printf("MOVE nets %u complete %d partial %d refused %d missing %u moved %u time %.0f ms\n",n,comp,part,ref,miss,mv,b-a); nc=0; }
  for(uint32_t k=0;k<nc;k++){ CpRouteBoardNet net={0}; net.net=cp_board_net_find(&idx,names[k]); if(net.net==CP_BOARD_NONE){printf("lost %s\n",names[k]);continue;}
    if(narrow>0){ net.min_width=(int32_t)(narrow*1e6); }
    double a=now(); if(!cp_route_board_net(&work,&net,&err)){printf("  %-28s refused %s: %s\n",names[k],err.reason,err.message);ref++;continue;}
    CpRouteResult r; memset(&r,0,sizeof r); r.tracks=tracks;r.track_capacity=4096;r.vias=vias;r.via_capacity=1024; double b=now();
    cp_route_connect(&work.scene,&work.rule,&sm,&r); double d=now(); ms[nm++]=d-a; if(r.outcome==CP_ROUTE_COMPLETE)comp++;else part++;
    if(r.outcome!=CP_ROUTE_COMPLETE||d-a>100) printf("  %-28s pads %u conn %u missing %u %s(%s) net %.1f route %.1f ms step %d\n",names[k],idx.nets[net.net].pad_count,r.connections,r.missing,why[r.reason],r.detail?r.detail:"",b-a,d-b,r.step);
    if(r.outcome==CP_ROUTE_PARTIAL){ for(uint32_t i=0;i<r.blocker_count&&i<5;i++){ CpRouteObject o=cp_route_board_object(&work,r.blockers[i]); printf("      blocker kind %d ref %d/%u\n",o.kind,o.ref.kind,o.ref.index);} }
    if(!cp_route_board_keep(&work,&r,&err)) die("keep"); }
  qsort(ms,(size_t)nm,sizeof(double),cmpd);
  if(nm) printf("%s: nets %u complete %d partial %d refused %d; median %.1f p95 %.1f max %.1f ms; new %u\n",v[1],nc,comp,part,ref,ms[nm/2],ms[(nm*95)/100],ms[nm-1],work.copper_count);
  CpRouteBoardEdits ed={ops,specs,16384,text,sizeof text,0}; if(!cp_route_board_edits(&work,&ed,&err)) die("edits");
  if(ed.count){ cp_board_batch_init(&batch,mem,64<<20); CpBatchRequest rq={&ws,ws.hash,&info,ops,ed.count,{pt,pn}}; if(!cp_board_batch_plan(&batch,&rq,&err)) die("plan"); if(!cp_board_batch_apply(&batch,&ws,&info,&err)) die("apply"); }
  f=fopen(v[2],"wb"); fwrite(ws.data,1,ws.len,f); fclose(f); return 0; }
