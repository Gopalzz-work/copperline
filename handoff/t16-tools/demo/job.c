#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "board_index.h"
#include "board_format.h"
#include "board_edit.h"
#include "dsn_board.h"
#include "dsn_write.h"
#include "ses_check.h"
static CpDsnRules rules; static char J[8<<20]; static char out[256<<20];
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec/1e9;}
int main(int c,char**v){
 CpError e={0};CpBoardWorkspace w={0};static CpBoardIndex ix;CpBoardInfo info;
 if(!cp_board_workspace_open_indexed(&w,v[1],0,&e)){printf("open %s %s\n",e.reason,e.message);return 1;}
 if(!cp_board_read(w.data,w.len,NULL,&info,&e)){printf("read %s %s\n",e.reason,e.message);return 1;}
 if(!cp_board_index_build(&ix,&w,&e)){printf("index %s %s\n",e.reason,e.message);return 1;}
 size_t n=0;FILE*f=fopen(v[2],"rb");if(f){n=fread(J,1,sizeof J,f);fclose(f);}
 if(!cp_dsn_rules_read(&rules,J,n,&e)){printf("rules %s %s\n",e.reason,e.message);return 1;}
 CpDsnBoardRequest rq={0};rq.keep_tracks=c>4&&strchr(v[4],'k');
 CpDsnMemory m={0};m.size=(size_t)256<<20;m.bytes=malloc(m.size);
 static CpDsnBoard b;double t=now();
 if(!cp_dsn_board_job(&ix,&rules,&rq,&m,&b,&e)){printf("JOB %s: %s\n",e.reason,e.message);return 2;}
 double t2=now();
 unsigned u[6]={0};for(uint32_t i=0;i<b.job.net_count;i++)u[b.uses[i]]++;
 printf("ok %.3fs mem %zuK nets %u routed %u drawn %u tied %u pad %u classes %u vt %u comps %u pads %u/%u copper %u wires %u vias %u keep %u cont %u planes %u left %u points %u\n",t2-t,b.memory_used/1024,b.job.net_count,b.routed_nets,u[2],u[3],u[4],b.job.class_count,b.job.via_type_count,b.job.component_count,b.job.pad_count,ix.counts.pads,b.job.copper_count,b.job.wire_count,b.job.via_count,b.job.keepout_count,b.job.contour_count,b.job.plane_count,b.left_out_zones,b.job.point_count);
 if(c>3){uint32_t cap=b.job.pad_count*4+1000;CpDsnWork wk={malloc(cap*4),cap};CpText t3;cp_text_init(&t3,out,sizeof out);
  if(!cp_dsn_write(&b.job,&wk,&t3,&e)){printf("WRITE %s: %s\n",e.reason,e.message);return 3;}
  f=fopen(v[3],"wb");fwrite(out,1,strlen(out),f);fclose(f);
  static CpSesResult r;uint32_t ic=b.job.copper_count+b.job.plane_count+b.job.wire_count+b.job.via_count+100000;
  CpSesWork sw={calloc(ic,sizeof(CpSesItem)),malloc(ic*4),ic,malloc(4*b.job.net_count),b.job.net_count};
  t=now();if(!cp_ses_count(&b.job,&sw,&r,&e))printf("COUNT %s: %s\n",e.reason,e.message);else printf("  connections %u by zones %u (%.2fs)\n",r.connections,r.by_zones,now()-t);if(getenv("OPEN"))for(uint32_t i=0;i<b.job.net_count;i++)if(sw.open[i]&&i<ix.net_count){char nm[512];cp_board_text_copy(&ix,ix.nets[i].name,nm,512);printf("   open %s %u use %d\n",nm,sw.open[i],b.uses[i]);}
 }
 if(c>4&&strchr(v[4],'d')){ /* dump */
  f=fopen("dump.txt","w");
  for(uint32_t i=0;i<b.job.net_count;i++){char nm[512]="";if(i<ix.net_count)cp_board_text_copy(&ix,ix.nets[i].name,nm,512);CpDsnClass k=b.job.classes[b.job.nets[i].net_class];fprintf(f,"N\t%u\t%s\t%d\t%d\t%d\t%d\n",i,nm,b.uses[i],k.width,k.clearance,k.via==UINT32_MAX?0:b.job.via_types[k.via].size);}
#define PTS(s) for(uint32_t zz=0;zz<(s).point_count;zz++)fprintf(f," %d,%d",b.job.points[(s).first_point+zz].x,b.job.points[(s).first_point+zz].y);
  for(uint32_t i=0;i<b.job.pad_count;i++){const CpDsnPad*p=&b.job.pads[i];fprintf(f,"P %u %d %d %u\n",i,p->position.x,p->position.y,p->net);for(uint32_t k=0;k<p->copper_count;k++){const CpDsnCopper*q=&b.job.copper[p->first_copper+k];fprintf(f,"C %u %llu %d",i,(unsigned long long)q->layers.bits[0],q->shape.width);PTS((q->shape))fputc('\n',f);}}
  for(uint32_t i=0;i<b.job.keepout_count;i++){const CpDsnKeepout*q=&b.job.keepouts[i];fprintf(f,"K %u %llu %d",q->tracks+2*q->vias,(unsigned long long)q->layers.bits[0],q->shape.width);PTS((q->shape))fputc('\n',f);}
  for(uint32_t i=0;i<b.job.contour_count;i++){const CpDsnContour*q=&b.job.contours[i];fprintf(f,"E %u 0 0",q->hole);PTS((*q))fputc('\n',f);}
  for(uint32_t i=0;i<b.job.plane_count;i++){const CpDsnPlane*q=&b.job.planes[i];fprintf(f,"Z %u %u 0",q->net,q->layer);PTS((*q))fputc('\n',f);}
  fclose(f);
 }
 return 0;}
