#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
#include "calc_field.h"
static CpFieldWork work;
static double u(void){ return rand()/(RAND_MAX+1.0);} 
static int32_t lg(double a,double b){ return (int32_t)(a*pow(b/a,u())); }
int main(int argc,char**argv){
  srand((unsigned)atoi(argv[1])); int n=atoi(argv[2]); int wide=argc>3; int bad=0; double worst=0, tmax=0,tsum=0;
  for(int i=0;i<n;i++){
    CpFieldTrace t={0}; double base=1+u()*(wide?5.6:3.5); double lo=wide?1000:50000, hi=wide?9e6:3e6;
    t.width_lower_nm=lg(lo,hi); t.thickness_nm=lg(wide?1000:12000,wide?500000:105000); t.width_upper_nm=(int32_t)fmax(1000,t.width_lower_nm+t.thickness_nm*(-2+3*u()));
    if(u()<.4) t.pair_gap_nm=lg(lo,hi); if(u()<.4) t.ground_gap_nm=lg(lo,hi);
    t.lower_count=1+(size_t)(u()*3); for(size_t k=0;k<t.lower_count;k++) t.lower[k]=(CpFieldLayer){lg(wide?1000:50000,wide?3e6:1.5e6),base*(1+2*u())};
    if(u()<.5){ t.upper_count=1+(size_t)(u()*2); for(size_t k=0;k<t.upper_count;k++) t.upper[k]=(CpFieldLayer){lg(wide?1000:50000,wide?3e6:1.5e6),base*(1+2*u())}; t.upper_plane=u()<.8; t.side_permittivity=base*(1+2*u());} 
    else if(u()<.5) t.coat=(CpFieldCoat){lg(wide?1000:8000,wide?100000:50000),lg(wide?1000:8000,wide?100000:50000),base*(1+2*u())};
    CpFieldLine l; clock_t a=clock(); cp_field_line(&t,&work,&l); double ms=1e3*(double)(clock()-a)/CLOCKS_PER_SEC; tsum+=ms; if(ms>tmax)tmax=ms;
    const CpCalcResult*r=&l.impedance;
    if(!r->has_value){ bad++; printf("NO %s w%d/%d t%d pg%d gg%d low",cp_calc_reason_text(r->reason),t.width_lower_nm,t.width_upper_nm,t.thickness_nm,t.pair_gap_nm,t.ground_gap_nm); for(size_t k=0;k<t.lower_count;k++)printf(" %d/%.1f",t.lower[k].thickness_nm,t.lower[k].permittivity); printf(" up%d",t.upper_plane); for(size_t k=0;k<t.upper_count;k++)printf(" %d/%.1f",t.upper[k].thickness_nm,t.upper[k].permittivity); printf(" coat %d %d %.1f grid %zux%zu\n",t.coat.laminate_nm,t.coat.trace_nm,t.coat.permittivity,work.grid.columns,work.grid.rows);} else { double e=(r->high-r->low)/2/r->value; if(e>worst)worst=e; }
  }
  printf("seed %s n %d refused %d worst %.3f%% mean %.0f ms max %.0f ms\n",argv[1],n,bad,100*worst,tsum/n,tmax); return 0;}
