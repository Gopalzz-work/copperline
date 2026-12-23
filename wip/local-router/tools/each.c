/* each local net alone: delete its tracks, route it again. each board.kicad_pcb max_pads max_mm limit seed */
#include "route_board.h"
#include "board_workspace.h"
#include "board.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
static CpBoardWorkspace ws; static CpBoardIndex idx; static CpDsnRules rules; static CpDsnBoard board;
static CpRouteBoard work; static CpError err; static CpBoardInfo info; static CpBoardBatch batch;
static CpRouteTrack tracks[4096]; static CpRouteVia vias[1024]; static CpBoardOp ops[16384]; static char uu[16384][40];
static double now(void){struct timespec t; clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&t); return t.tv_sec*1e3+t.tv_nsec/1e6;}
static int die(const char*w){printf("ERR %s: %s: %s\n",w,err.reason,err.message);exit(2);}
static char *slurp(const char*p,size_t*n){FILE*f=fopen(p,"rb"); if(!f){*n=0;return NULL;} fseek(f,0,2); *n=(size_t)ftell(f); rewind(f); char*b=malloc(*n+1); if(fread(b,1,*n,f)!=*n)exit(3); b[*n]=0; fclose(f); return b;}
static int cmpd(const void*a,const void*b){double x=*(const double*)a,y=*(const double*)b;return x<y?-1:x>y;}
typedef struct {CpRouteTrack t; CpBoardPoint mid; bool arc;} Old; static Old old[4096]; static CpRouteVia oldv[1024]; static int32_t olds[1024][2]; static int no_,nv_;
static void oracle(const char*name){ CpRouteCheck ck; int bad=0; for(int i=0;i<no_&&bad<4;i++){ CpRouteCopper c={&old[i].t,1,NULL,0}; if(old[i].arc)continue; CpRouteRule ru=work.rule; if(old[i].t.width<ru.min_width)ru.min_width=old[i].t.width; if(!cp_route_check(&work.scene,&ru,&c,&ck)&&ck.fault!=CP_ROUTE_FAULT_ANGLE){ CpRouteObject o={0}; if(ck.item!=CP_BOARD_NONE)o=cp_route_board_object(&work,work.scene.items[ck.item].object); printf("     original %s track %.3f,%.3f %.3f,%.3f L%u: fault %d dist %lld need %lld item kind %d obj %d:%d/%u net %u own %u\n",name,old[i].t.from.x/1e6,old[i].t.from.y/1e6,old[i].t.to.x/1e6,old[i].t.to.y/1e6,old[i].t.layer,ck.fault,(long long)ck.distance,(long long)ck.needed,ck.item!=CP_BOARD_NONE?(int)work.scene.items[ck.item].kind:-1,o.kind,o.ref.kind,o.ref.index,ck.item!=CP_BOARD_NONE?work.scene.items[ck.item].net:0,ru.net); bad++; } }
 for(int i=0;i<nv_&&bad<4;i++){ CpRouteCopper c={NULL,0,&oldv[i],1}; CpRouteRule ru=work.rule; ru.via_size=olds[i][0]; ru.via_drill=olds[i][1]; if(!cp_route_check(&work.scene,&ru,&c,&ck)){ CpRouteObject o={0}; if(ck.item!=CP_BOARD_NONE)o=cp_route_board_object(&work,work.scene.items[ck.item].object); printf("     original %s via %.3f,%.3f: fault %d dist %lld need %lld item kind %d obj %d:%d/%u\n",name,oldv[i].at.x/1e6,oldv[i].at.y/1e6,ck.fault,(long long)ck.distance,(long long)ck.needed,ck.item!=CP_BOARD_NONE?(int)work.scene.items[ck.item].kind:-1,o.kind,o.ref.kind,o.ref.index); bad++; } } }
int main(int c,char**v){
  int maxpads=c>2?atoi(v[2]):6; double maxmm=c>3?atof(v[3]):20; int lim=c>4?atoi(v[4]):100; unsigned seed=c>5?(unsigned)atoi(v[5]):1; int through=c>6?atoi(v[6]):1; double show=c>7?atof(v[7]):100; const char*only=c>8&&v[8][0]!='-'?v[8]:NULL; int orig_w=c>9?atoi(v[9]):0;
  if(!cp_board_workspace_open_indexed(&ws,v[1],CP_BOARD_MAX_EDIT,&err)) die("open");
  if(!cp_board_read(ws.data,ws.len,NULL,&info,&err)) die("read");
  char pro[4096]; snprintf(pro,sizeof pro,"%s",v[1]); strcpy(strstr(pro,".kicad_pcb"),".kicad_pro"); size_t pn; char*pt=slurp(pro,&pn);
  if(!cp_dsn_rules_read(&rules,pt,pn,&err)) die("rules");
  if(!cp_board_index_build(&idx,&ws,&err)) die("index");
  uint32_t *cand=malloc(sizeof(uint32_t)*(idx.net_count+1)); uint32_t nc=0;
  for(uint32_t i=0;i<idx.net_count;i++){ const CpBoardNet*n=&idx.nets[i]; if(only){char nm[4096]; cp_board_text_copy(&idx,n->name,nm,sizeof nm); if(!strcmp(nm,only))cand[nc++]=i; continue;}
    if(n->pad_count<2||n->pad_count>(uint32_t)maxpads||n->track_count==0||n->name.len==0)continue; CpBoardBox b={{INT32_MAX,INT32_MAX},{INT32_MIN,INT32_MIN}};
    for(uint32_t k=0;k<n->item_count;k++){CpBoardRef r=idx.net_items[n->first_item+k]; if(r.kind!=CP_BOARD_KIND_PAD)continue; CpBoardPoint p=idx.pads[r.index].position; if(p.x<b.min.x)b.min.x=p.x; if(p.y<b.min.y)b.min.y=p.y; if(p.x>b.max.x)b.max.x=p.x; if(p.y>b.max.y)b.max.y=p.y;}
    if(hypot((double)b.max.x-b.min.x,(double)b.max.y-b.min.y)<=maxmm*1e6) cand[nc++]=i; }
  srand(seed); for(uint32_t i=nc;i>1;i--){uint32_t j=(uint32_t)rand()%i,t=cand[i-1];cand[i-1]=cand[j];cand[j]=t;} if((uint32_t)lim<nc)nc=(uint32_t)lim;
  char (*names)[4096]=malloc(4096*(nc+1)); for(uint32_t k=0;k<nc;k++) cp_board_text_copy(&idx,idx.nets[cand[k]].name,names[k],4096);
  char*orig=malloc(ws.len); size_t olen=ws.len; memcpy(orig,ws.data,olen); uint64_t oh=ws.hash;
  char*mem=malloc(64<<20); CpDsnMemory dm={malloc(256<<20),256<<20}; CpRouteMemory rm={malloc(256<<20),256<<20}; CpRouteMemory sm={malloc(CP_ROUTE_MEMORY),CP_ROUTE_MEMORY};
  double*ms=malloc(sizeof(double)*(nc+1)); int nm=0,comp=0,part=0,ref=0,skip=0; double open_ms=0;
  static const char*why[]={"none","bad","large","end_closed","no_way","region","work","CHECK","no_layer"};
  for(uint32_t k=0;k<nc;k++){
    memcpy(ws.data,orig,olen); ws.len=olen; ws.hash=oh; if(!cp_board_read(ws.data,ws.len,NULL,&info,&err)) die("read"); if(!cp_board_index_build(&idx,&ws,&err)) die("index");
    const CpBoardNet*n=&idx.nets[cp_board_net_find(&idx,names[k])]; size_t no=0; no_=nv_=0; int32_t wmin=INT32_MAX,wmax=0,vs=INT32_MAX,vd=0; for(uint32_t i=0;i<n->item_count;i++){CpBoardRef r=idx.net_items[n->first_item+i]; if(r.kind==CP_BOARD_KIND_TRACK){int32_t w=idx.tracks[r.index].width; if(w<wmin)wmin=w; if(no_<4096){const CpBoardSegment*q=&idx.tracks[r.index]; old[no_].t=(CpRouteTrack){q->start,q->end,w,q->layer}; old[no_].arc=q->arc; no_++;} if(w>wmax)wmax=w;} if(r.kind==CP_BOARD_KIND_VIA&&nv_<1024){oldv[nv_].at=idx.vias[r.index].position;olds[nv_][0]=idx.vias[r.index].size;olds[nv_][1]=idx.vias[r.index].drill;nv_++;} if(r.kind==CP_BOARD_KIND_VIA&&idx.vias[r.index].size<vs){vs=idx.vias[r.index].size;vd=idx.vias[r.index].drill;}}
    for(uint32_t i=0;i<n->item_count;i++){ CpBoardRef r=idx.net_items[n->first_item+i]; if(r.kind!=CP_BOARD_KIND_TRACK&&r.kind!=CP_BOARD_KIND_VIA)continue; CpBoardFacts f; cp_board_facts(&idx,r,&f); cp_board_text_copy(&idx,f.source->uuid,uu[no],40); CpBoardOp o={0}; o.kind=CP_EDIT_DELETE;o.uuid=uu[no];ops[no++]=o;}
    cp_board_batch_init(&batch,mem,64<<20); CpBatchRequest rq={&ws,ws.hash,&info,ops,no,{pt,pn}};
    if(!cp_board_batch_plan(&batch,&rq,&err)||!cp_board_batch_apply(&batch,&ws,&info,&err)){skip++;continue;}
    if(!cp_board_index_build(&idx,&ws,&err)) die("index2");
    double t0=now(); CpDsnBoardRequest q={NULL,{{0,0}},true}; if(!cp_dsn_board_job(&idx,&rules,&q,&dm,&board,&err)) die("job");
    CpRouteBoardOptions op={8192,rules.minimums,0,0,(bool)through}; if(!cp_route_board_open(&work,&idx,&rules,&board,&op,&rm,&err)) die("open route");
    if(getenv("TOL")){int t=atoi(getenv("TOL")); for(uint32_t i=0;i<=idx.net_count;i++)work.clearances[i]-=t; for(uint32_t i=0;i<work.board_items;i++)if(work.items[i].kind==CP_ROUTE_COPPER)work.items[i].clearance-=t;} double a=now(); open_ms+=a-t0; CpRouteBoardNet net={0}; net.net=cp_board_net_find(&idx,names[k]); if(orig_w){net.width=wmax;net.min_width=wmin; if(vd>0){net.via_size=vs;net.via_drill=vd;}}
    if(!cp_route_board_net(&work,&net,&err)){printf("  %-28s refused %s: %s\n",names[k],err.reason,err.message);ref++;continue;}
    CpRouteResult r; memset(&r,0,sizeof r); r.tracks=tracks;r.track_capacity=4096;r.vias=vias;r.via_capacity=1024; double b=now();
    cp_route_connect(&work.scene,&work.rule,&sm,&r); double d=now(); ms[nm++]=d-a; if(r.outcome==CP_ROUTE_COMPLETE)comp++;else part++;
    if(r.outcome!=CP_ROUTE_COMPLETE||d-a>show){ printf("  %-28s pads %u conn %u missing %u %s(%s) net %.1f route %.1f ms step %d searched %llu w %d c %d",names[k],idx.nets[net.net].pad_count,r.connections,r.missing,why[r.reason],r.detail?r.detail:"",b-a,d-b,r.step,(unsigned long long)r.searched,work.rule.width,work.rule.clearance);
      if(r.outcome==CP_ROUTE_PARTIAL){ printf(" by"); for(uint32_t i=0;i<r.blocker_count&&i<5;i++){ CpRouteObject o=cp_route_board_object(&work,r.blockers[i]); printf(" %d:%d/%u",o.kind,o.ref.kind,o.ref.index);} } printf("\n"); if(r.outcome!=CP_ROUTE_COMPLETE)oracle(names[k]); }
  }
  qsort(ms,(size_t)nm,sizeof(double),cmpd); const char*bn=strrchr(v[1],'/');
  if(nm) printf("%s: nets %u skipped %d complete %d partial %d refused %d; median %.1f p95 %.1f max %.1f ms; job and open %.1f ms\n",bn+1,nc,skip,comp,part,ref,ms[nm/2],ms[(nm*95)/100],ms[nm-1],open_ms/nm);
  return 0; }
