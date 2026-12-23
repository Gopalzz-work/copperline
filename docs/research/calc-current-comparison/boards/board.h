/* Reads the text of export.py. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "calc_heat.h"
static CpSheetWork work;
static CpCopperShape shapes[60000], some[60000]; static int shape_net[60000]; static uint32_t shape_count;
static CpBoardPoint points[CP_COPPER_MAX_POINTS]; static uint32_t point_count;
typedef struct { char name[32]; int net; CpCopperShape area; uint8_t layer; } Pad;
static Pad pads[8000]; static uint32_t pad_count;
typedef struct { int net; int32_t x,y,drill; uint8_t top,bottom; char name[32]; } Hole;
static Hole holes[4000]; static uint32_t hole_count;
static char names[256][64];
static CpCopperRange R(double a,double b){CpCopperRange r={true,a,b};return r;}
static int net_of(const char*n){for(int i=0;i<256;i++)if(!strcmp(names[i],n))return i;fprintf(stderr,"no net %s\n",n);exit(1);}
static CpCopperShape poly(FILE*f,int layer){uint32_t n;if(fscanf(f,"%u",&n)!=1)exit(2);
  CpCopperShape s={CP_COPPER_POLYGON,(uint8_t)layer,{0,0},{0,0},0,point_count,n};
  for(uint32_t i=0;i<n;i++){if(fscanf(f,"%d %d",&points[point_count].x,&points[point_count].y)!=2)exit(2);point_count++;}return s;}
static void load(const char*path,uint8_t last){
  FILE*f=fopen(path,"r");char k[4];int l,n;if(!f)exit(3);
  while(fscanf(f,"%3s",k)==1){CpCopperShape s={0};
    if(k[0]=='N'){char b[64];if(fscanf(f,"%d %63s",&n,b)!=2)exit(2);strcpy(names[n],b);}
    else if(k[0]=='O'||k[0]=='P'){if(fscanf(f,"%d %d",&l,&n)!=2)exit(2);s=poly(f,l);shape_net[shape_count]=k[0]=='O'?-1:n;shapes[shape_count++]=s;}
    else if(k[0]=='T'){if(fscanf(f,"%d %d %d %d %d %d %d",&l,&n,&s.start.x,&s.start.y,&s.end.x,&s.end.y,&s.width)!=7)exit(2);s.form=CP_COPPER_TRACK;s.layer=(uint8_t)l;shape_net[shape_count]=n;shapes[shape_count++]=s;}
    else if(k[0]=='D'){if(fscanf(f,"%d %d %d %d %d",&l,&n,&s.start.x,&s.start.y,&s.width)!=5)exit(2);s.form=CP_COPPER_DISC;s.end=s.start;s.layer=(uint8_t)l;shape_net[shape_count]=n;shapes[shape_count++]=s;}
    else if(k[0]=='A'){Pad p;if(fscanf(f,"%d %d %31s",&l,&n,p.name)!=3)exit(2);p.net=n;p.layer=(uint8_t)l;p.area=poly(f,l);shape_net[shape_count]=n;shapes[shape_count++]=p.area;pads[pad_count++]=p;}
    else if(k[0]=='V'){Hole h;int a,b;if(fscanf(f,"%d %d %d %d %d %d",&a,&b,&h.net,&h.x,&h.y,&h.drill)!=6)exit(2);h.top=(uint8_t)a;h.bottom=(uint8_t)b;strcpy(h.name,"via");holes[hole_count++]=h;}
    else if(k[0]=='H'){Hole h;if(fscanf(f,"%d %31s %d %d %d",&h.net,h.name,&h.x,&h.y,&h.drill)!=5)exit(2);h.top=0;h.bottom=last;holes[hole_count++]=h;}
    else exit(4);}
  fclose(f);printf("%u shapes, %u points, %u pads, %u holes\n",shape_count,point_count,pad_count,hole_count);}
static CpCopperShape disc_of(const Hole*h){CpCopperShape s={CP_COPPER_DISC,0,{h->x,h->y},{h->x,h->y},h->drill,0,0};return s;}
static CpCopperContact contacts[8000]; static uint32_t contact_count;
/* Holes of a net (or all) as plated joints, and the pads in list (comma separated) as terminal t. */
static void add_holes(int net,CpCopperRange plating){for(uint32_t i=0;i<hole_count;i++)if(net<0||holes[i].net==net){CpCopperContact c={disc_of(&holes[i]),holes[i].top,holes[i].bottom,CP_SHEET_NO_TERMINAL,plating};contacts[contact_count++]=c;}}
static int in_list(const char*list,const char*name){char b[256];strcpy(b,list);for(char*t=strtok(b,",");t;t=strtok(NULL,","))if(!strcmp(t,name))return 1;return 0;}
static void add_pads(int net,const char*list,uint32_t t,int through,uint8_t last){int found=0;
  for(uint32_t i=0;i<hole_count&&through;i++)if((net<0||holes[i].net==net)&&in_list(list,holes[i].name)){
    for(uint32_t k=0;k<contact_count;k++)if(contacts[k].area.start.x==holes[i].x&&contacts[k].area.start.y==holes[i].y&&contacts[k].terminal==CP_SHEET_NO_TERMINAL)contacts[k--]=contacts[--contact_count];
    CpCopperContact c={disc_of(&holes[i]),0,last,t,{false,0,0}};contacts[contact_count++]=c;found++;}
  for(uint32_t i=0;i<pad_count&&!through;i++)if((net<0||pads[i].net==net)&&in_list(list,pads[i].name)){CpCopperContact c={pads[i].area,pads[i].layer,pads[i].layer,t,{false,0,0}};contacts[contact_count++]=c;found++;}
  if(!found){fprintf(stderr,"no pad %s\n",list);exit(5);}}
static CpCopperDrawing net_drawing(int net){uint32_t n=0;for(uint32_t i=0;i<shape_count;i++)if(shape_net[i]==net)some[n++]=shapes[i];CpCopperDrawing d={some,n,points,point_count};return d;}
static void show(const char*n,const CpCalcResult*r,double k,const char*u){if(r->state==CP_CALC_CALCULATED)printf("  %-34s %.3f (%.3f to %.3f) %s\n",n,r->value*k,r->low*k,r->high*k,u);else printf("  %-34s NOT CHECKED: %s %s given %g limit %g..%g\n",n,cp_calc_reason_text(r->reason),r->subject?r->subject:"",r->given,0.,0.);}
