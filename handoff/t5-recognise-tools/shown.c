#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include "../tests/recognise_board.h"
#include "../src/recognise.h"
#include "../src/board_workspace.h"
static TestBoard b; static CpRecognition r; static CpOblSet s; static CpError e; static char src[4194304];
static CpBoardWorkspace w; static CpBoardIndex x;
int main(int c,char**v){ const CpBoardIndex*ix=&b.index; bool brief=c>2;
 size_t n=strlen(v[1]);
 if(n>10&&!strcmp(v[1]+n-10,".kicad_pcb")){ if(!cp_board_workspace_open_indexed(&w,v[1],CP_BOARD_EDIT_SLACK,&e)||!cp_board_index_build(&x,&w,&e)){printf("open %s\n",e.message);return 1;} ix=&x;}
 else { FILE*f=fopen(v[1],"r"); if(!f)return 2; size_t k=fread(src,1,sizeof src-1,f); src[k]=0; fclose(f); if(!test_board_make(&b,src)){puts("bad board");return 1;} }
 cp_obl_init(&s); clock_t t=clock();
 bool ok=cp_recognise(&r,ix, NULL,&e); double ms=1000.0*(double)(clock()-t)/CLOCKS_PER_SEC; if(!ok)printf("ERR %s\n",e.message);
 if(brief&&v[2][0]=='t'){printf("matches %zu obl %zu %.1f ms\n",r.match_count,s.count,ms);return 0;}
 for(size_t i=0;i<r.match_count;i++){CpRecogMatch*m=&r.matches[i];printf("%s%s %s",m->possible?"?":"",cp_recog_kind_name(m->kind),m->name);
  if(!brief){for(size_t k=0;k<m->fact_count;k++)printf(" | %s",m->facts[k]);} if(m->missing[0])printf(" || MISSING %s",m->missing);puts("");
  if(!brief||v[2][0]=='o')for(size_t k=0;k<m->number_count;k++){for(size_t q=0;q<s.count;q++){const CpObligation*o=&s.items[q];if(o->number!=r.numbers[m->first_number+k])continue;
   const CpOblRule*ru=cp_obl_rule(o->rule);printf("     %s:",ru?ru->name:"?");for(size_t z=0;z<o->object_count;z++){const CpOblObject*j=cp_obl_object(&s,o,z);printf(" %c:%s",j->role==CP_OBL_ROLE_SUBJECT?'S':j->role==CP_OBL_ROLE_SERVES?'V':j->role==CP_OBL_ROLE_REFERENCE?'R':'A',j->name);}puts("");}}
 } return 0;}
