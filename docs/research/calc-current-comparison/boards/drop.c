#include "board.h"
static CpCopperAnswer a;
/* TIDA-00795: from the terminal T1 to T2 at 30 A. */
int main(int argc,char**argv){(void)argc;load(argv[1],1);
  const double amp=30.;const CpCopperRange plating=R(18e-6,30e-6);
  CpCopperSheet sheets[2]={{R(65e-6,75e-6),R(1.55e-3,1.75e-3)},{R(65e-6,75e-6),R(1.55e-3,1.75e-3)}};
  struct{const char*net,*from;int hole;const char*to;int hole2;const char*probe;}s[4]={
    {"LDO_SUPPLY_1","T1.1",1,"Q1.4",0,NULL},{"NetD2_1","Q1.3",0,"Q2.3",0,"TP1.1"},{"NetQ2_4","Q2.4",0,"R1.1,R3.1",0,"TP2.1"},{"LDO_SUPPLY_2","R1.2,R3.2",0,"T2.1",1,NULL}};
  for(int i=0;i<4;i++){int n=net_of(s[i].net);contact_count=0;add_holes(n,plating);
    add_pads(n,s[i].from,0,s[i].hole,1);add_pads(n,s[i].to,1,s[i].hole2,1);
    CpCopperTerminal t[3]={{false,0,true},{true,amp,false},{true,0,false}};
    if(s[i].probe)add_pads(n,s[i].probe,2,1,1);
    CpCopperNet net={0};net.drawing=net_drawing(n);net.sheets=sheets;net.sheet_count=2;net.contacts=contacts;net.contact_count=contact_count;net.terminals=t;net.terminal_count=s[i].probe?3:2;
    net.resistivity=R(1.7241e-8,1.80e-8);net.temperature=R(25,75);net.edge=R(0,25e-6);net.window_nm=500000;net.target=.03;
    cp_copper_solve(&work,&net,&a);printf("%s: %s to %s, %u contacts, %u cells, status %d\n",s[i].net,s[i].from,s[i].to,contact_count,a.sheet.cells,a.sheet.status);
    show("drop",&a.drop[1],1e3,"mV");if(s[i].probe)show("drop to the test point",&a.drop[2],1e3,"mV");show("power",&a.power,1,"W");show("density",&a.density,1e-6,"A/mm2");show("hole current",&a.hole_current,1,"A");}
}
