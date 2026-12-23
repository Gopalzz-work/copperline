/* rt board pro dir tracks.txt timeout [k] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "board_index.h"
#include "board_format.h"
#include "board_edit.h"
#include "dsn_board.h"
#include "freerouting_run.h"
#include "ses_geom.h"
static CpDsnRules rules; static char J[8<<20]; static char text[64<<20],lg[1<<20];
int main(int c,char**v){
 CpError e={0};CpBoardWorkspace w={0};static CpBoardIndex ix;CpBoardInfo info;
 if(!cp_board_workspace_open_indexed(&w,v[1],0,&e)||!cp_board_read(w.data,w.len,NULL,&info,&e)||!cp_board_index_build(&ix,&w,&e)){printf("read %s %s\n",e.reason,e.message);return 1;}
 size_t n=0;FILE*f=fopen(v[2],"rb");if(f){n=fread(J,1,sizeof J,f);fclose(f);}
 if(!cp_dsn_rules_read(&rules,J,n,&e)){printf("rules %s %s\n",e.reason,e.message);return 1;}
 CpDsnBoardRequest rq={0};rq.keep_tracks=c>6&&strchr(v[6],'k');
 CpDsnMemory m={0};m.size=(size_t)64<<20;m.bytes=malloc(m.size);static CpDsnBoard b;
 if(!cp_dsn_board_job(&ix,&rules,&rq,&m,&b,&e)){printf("JOB %s: %s\n",e.reason,e.message);return 2;}
 uint32_t N=200000;CpRouterStorage st={text,sizeof text,lg,sizeof lg,{malloc(4*N),N},{calloc(N,sizeof(CpSesItem)),malloc(4*N),N,malloc(4*N),N},{calloc(N,sizeof(CpSesWire)),N,0,calloc(N,sizeof(CpSesVia)),N,0,calloc(N,1),N,0,0}};
 static CpRouterReport r;CpRouterRequest q={"/tmp/fr-real.sh",v[3],(unsigned)atoi(v[5])};
 bool ok=cp_freerouting_route(&b.job,&q,&st,&r,&e);
 printf("ok=%d %s %s outcome %d nets %u skipped %u connections %u unrouted %u by zones %u wires %u vias %u outside %u zonetracks %u router %lums engine %lums stopped %d line %u\n",ok,e.reason,ok?"":e.message,r.outcome,r.copper.nets,r.copper.skipped_nets,r.copper.connections,r.copper.unrouted,r.copper.by_zones,r.copper.wires,r.copper.vias,r.copper.outside,r.copper.zone_tracks,(unsigned long)r.router_ms,(unsigned long)r.engine_ms,r.stopped,st.session.line);
 if(!ok&&st.session.line){for(uint32_t i=0;i<N&&st.session.wires[i].width;i++){CpSesWire*x=&st.session.wires[i];if(x->line!=st.session.line)continue;
  printf("  wire n%u l%u w%d %d,%d %d,%d\n",x->net,(unsigned)x->layer,x->width,x->ends[0].x,x->ends[0].y,x->ends[1].x,x->ends[1].y);
  for(uint32_t k=0;k<b.job.keepout_count;k++){const CpDsnKeepout*a=&b.job.keepouts[k];CpSesShape o={&b.job.points[a->shape.first_point],a->shape.point_count,a->shape.width/2.0,a->shape.filled,0},s={x->ends,2,x->width/2.0,0,0};
   if(a->tracks&&(a->layers.bits[0]>>x->layer&1)&&cp_ses_closer(&o,&s,-1000))printf("  area %u pts %u w %d clr %d tracks %d vias %d first %d,%d layers %llx\n",k,a->shape.point_count,a->shape.width,a->clearance,a->tracks,a->vias,o.points[0].x,o.points[0].y,(unsigned long long)a->layers.bits[0]);}}}
 if(!ok){f=fopen(getenv("BAD")?getenv("BAD"):"/tmp/w2/bad.ses","w");fputs(text,f);fclose(f);
  if(st.session.line){char*x=text;for(uint32_t i=1;i<st.session.line&&x;i++){x=strchr(x,'\n');if(x)x++;}if(x)printf("  >> %.*s\n",160,x);}
  if(st.session.net<ix.net_count){char nm[512];cp_board_text_copy(&ix,ix.nets[st.session.net].name,nm,512);printf("  net %s use %d\n",nm,b.uses[st.session.net]);}return 3;}
 f=fopen(v[4],"w");
 for(uint32_t i=0;i<ix.counts.tracks;i++)if(b.kept_tracks[i])fprintf(f,"K\t%.*s\n",(int)ix.tracks[i].source.uuid.len,w.data+ix.tracks[i].source.uuid.start);
 for(uint32_t i=0;i<ix.counts.vias;i++)if(b.kept_vias[i])fprintf(f,"K\t%.*s\n",(int)ix.vias[i].source.uuid.len,w.data+ix.vias[i].source.uuid.start);
 for(uint32_t i=0;i<b.job.net_count;i++)if(i<ix.net_count){char nm[512];cp_board_text_copy(&ix,ix.nets[i].name,nm,512);fprintf(f,"N\t%u\t%s\t%d\t%u\n",i,nm,b.uses[i],st.work.open[i]);}
 for(uint32_t i=0;i<st.session.wire_count;i++){CpSesWire*x=&st.session.wires[i];if(x->added)fprintf(f,"W\t%u\t%d\t%u\t%d\t%d\t%d\t%d\n",x->net,x->width,(unsigned)x->layer,x->ends[0].x,x->ends[0].y,x->ends[1].x,x->ends[1].y);}
 for(uint32_t i=0;i<st.session.via_count;i++){CpSesVia*x=&st.session.vias[i];if(x->added){CpDsnViaType*t=(CpDsnViaType*)&b.job.via_types[x->type];fprintf(f,"V\t%u\t%d\t%d\t%d\t%d\t%llu\n",x->net,t->size,b.drills[x->type],x->position.x,x->position.y,(unsigned long long)t->layers.bits[0]);}}
 fclose(f);return 0;}
