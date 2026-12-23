#include "board.h"
static CpCopperAnswer a; static CpHeatAnswer h; static CpSheetPatch patches[400000]; static uint32_t patch_count;
/* TIDA-020065 at the current argv[2]. Copper losses of the power path, then the board. */
int main(int argc,char**argv){load(argv[1],3);const double amp=atof(argv[2]);const int skip=argc>3;
  const CpCopperRange plating=R(18e-6,30e-6);
  CpCopperSheet sheets[4]={{R(66e-6,76e-6),R(.25e-3,.26e-3)},{R(32e-6,37e-6),R(.96e-3,1e-3)},{R(32e-6,37e-6),R(.25e-3,.26e-3)},{R(66e-6,76e-6),R(.2e-3,.3e-3)}};
  struct{const char*net,*from;int hole;const char*to;int hole2;}s[5]={{"Batt_In","J1.1",1,"Q1.1,Q1.2,Q1.3",0},{"FETS_DRAIN","Q1.5",0,"Q2.5",0},{"FETS_SOURCE","Q2.1,Q2.2,Q2.3",0,"R14.2",0},{"Output","R14.1",0,"J2.2",1},{"GND","J2.1",1,"J1.2",1}};
  double low=0,mid=0,high=0;
  for(int i=0;i<5&&!skip;i++){int n=net_of(s[i].net);contact_count=0;add_holes(n,plating);
    add_pads(n,s[i].from,0,s[i].hole,3);add_pads(n,s[i].to,1,s[i].hole2,3);
    CpCopperTerminal t[2]={{false,0,true},{true,amp,false}};
    CpCopperNet net={0};net.drawing=net_drawing(n);net.sheets=sheets;net.sheet_count=4;net.contacts=contacts;net.contact_count=contact_count;net.terminals=t;net.terminal_count=2;
    net.resistivity=R(1.7241e-8,1.80e-8);net.temperature=R(30,75);net.edge=R(0,25e-6);net.window_nm=500000;net.target=.05;net.losses=patches+patch_count;net.loss_capacity=400000-patch_count;
    cp_copper_solve(&work,&net,&a);printf("%s: %u contacts, %u cells, status %d\n",s[i].net,contact_count,a.sheet.cells,a.sheet.status);
    show("drop",&a.drop[1],1e3,"mV");show("power",&a.power,1,"W");
    if(a.power.state!=CP_CALC_CALCULATED)return 1;
    patch_count+=a.sheet.loss_count;low+=a.power.low;mid+=a.power.value;high+=a.power.high;}
  printf("copper loss %.3f (%.3f to %.3f) W in %u places\n",mid,low,high,patch_count);
  /* The still air above the board, from the area divided by the edge. */
  CpCalcResult top;const double size=.10164*.07023/(2*(.10164+.07023));
  CpHeatAir air={CP_HEAT_SIDE_UP,R(size,size),R(40,60),R(25,25),R(.85,.95)};cp_heat_still_air(&top,&air);show("coefficient of the top",&top,1,"W/(m2 K)");
  contact_count=0;add_holes(-1,plating);
  static const char*src[4]={"Q1.5","Q2.5","R14.1,R14.2","-"};
  add_pads(-1,src[0],0,0,3);add_pads(-1,src[1],1,0,3);add_pads(-1,"R14.1",2,0,3);add_pads(-1,"R14.2",3,0,3);
  const int32_t spot[2][2]={{149500000,104800000},{145400000,106500000}};
  for(int k=0;k<2;k++){CpCopperShape d={CP_COPPER_DISC,0,{spot[k][0],spot[k][1]},{spot[k][0],spot[k][1]},1000000,0,0};CpCopperContact c={d,0,0,(uint32_t)(4+k),{false,0,0}};contacts[contact_count++]=c;}
  const double q=amp*amp;
  CpCopperRange sources[6]={R(q*1.06e-3,q*1.4e-3*1.25),R(q*1.06e-3,q*1.4e-3*1.25),R(q*.495e-3,q*.505e-3),R(q*.495e-3,q*.505e-3),R(0,0),R(0,0)};
  CpHeatSheet hs[4]={{R(66e-6,76e-6),R(.19e-3,.215e-3)},{R(32e-6,37e-6),R(.9e-3,.99e-3)},{R(32e-6,37e-6),R(.19e-3,.215e-3)},{R(66e-6,76e-6),R(0,0)}};
  CpHeatBoard b={0};b.drawing.shapes=shapes;b.drawing.shape_count=shape_count;b.drawing.points=points;b.drawing.point_count=point_count;
  b.sheets=hs;b.sheet_count=4;b.contacts=contacts;b.contact_count=contact_count;b.sources=sources;b.source_count=6;
  b.losses=patches;b.loss_count=patch_count;b.loss_scale=patch_count?R(low/mid,high/mid):R(1,1);
  b.copper=R(370,400);b.along=R(.6,.9);b.through=R(.25,.4);b.top=R(top.low,top.high);b.bottom=R(5,12);b.ambient=R(24,26);b.edge=R(0,25e-6);b.target=.06;
  if(getenv("MID")){ /* One value in the middle of each input. */
    for(int i=0;i<6;i++){const double m=.5*(sources[i].low+sources[i].high);sources[i]=R(m,m);}
    for(int i=0;i<4;i++){double m=.5*(hs[i].thickness.low+hs[i].thickness.high);hs[i].thickness=R(m,m);m=.5*(hs[i].insulation.low+hs[i].insulation.high);hs[i].insulation=R(m,m);}
    for(uint32_t i=0;i<contact_count;i++)if(contacts[i].terminal==CP_SHEET_NO_TERMINAL)contacts[i].plating=R(24e-6,24e-6);
    b.loss_scale=R(1,1);b.copper=R(385,385);b.along=R(.75,.75);b.through=R(.3,.3);b.top=R(top.value,top.value);b.bottom=R(8.5,8.5);b.ambient=R(25,25);b.edge=R(0,0);b.target=.05;}
  cp_heat_solve(&work,&b,&h);printf("board: %u contacts, %u cells, %u rounds, status %d, power %g %g\n",contact_count,h.sheet.cells,h.sheet.rounds,h.sheet.status,h.sheet.power[0],h.sheet.power[1]);
  static const char*nm[6]={"Q1 pad","Q2 pad","R14 pad 1","R14 pad 2","spot 25 A","spot 30 A"};
  for(int i=0;i<6;i++)show(nm[i],&h.source[i],1,"degC");show("peak",&h.peak,1,"degC");printf("  at %.2f %.2f layer %u\n",h.peak_at.x*1e-6,h.peak_at.y*1e-6,h.peak_layer);}
