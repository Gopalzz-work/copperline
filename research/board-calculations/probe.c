#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "calc.h"
#include "calc_field.h"
static CpFieldWork w;
static double r(double a,double b){return a+(b-a)*drand48();}
static int32_t lr(double a,double b){return (int32_t)(a*pow(b/a,drand48()));}
static double truth(CpFieldTrace t,double *est){CpFieldLine l;t.frequency_low_hz=t.frequency_high_hz=0;cp_field_line(&t,&w,&l);
 if(!l.impedance.has_value||l.band_low_hz<=0||l.band_high_hz<=1.2*l.band_low_hz)return 0;*est=l.band_low_hz;double f=*est;
 for(int i=0;i<6;i++){t.frequency_low_hz=t.frequency_high_hz=f;cp_field_line(&t,&w,&l);if(l.band_low_hz<=0)return 0;f=l.band_low_hz;}
 t.frequency_low_hz=t.frequency_high_hz=1.0005*f;if(!cp_field_line(&t,&w,&l))return 0;
 t.frequency_low_hz=t.frequency_high_hz=0.9995*f;if(cp_field_line(&t,&w,&l))return 0;return f;}
static int32_t j(int32_t x,double s){double y=x*exp(s*r(-1,1));return x==0?0:(int32_t)(y<1000?1000:y);}
int main(int c,char**v){(void)c;srand48(atol(v[1]));double e=0,f;CpFieldLine l;
 CpFieldTrace t={.width_lower_nm=103207,.width_upper_nm=70899,.thickness_nm=43510,.pair_gap_nm=289761,.ground_gap_nm=75414,.lower={{403145,4.3}},.lower_count=1,.upper={{874736,4.3}},.upper_count=1,.upper_plane=true,.side_permittivity=4.3};
 f=truth(t,&e);double best=100*(e/f-1);
 if(atol(v[1])==0){printf("L1 case: estimate %.6g true %.6g error %.3f %%\n",e,f,best);t.frequency_low_hz=e;t.frequency_high_hz=1e9;bool ok=cp_field_line(&t,&w,&l);printf("at the estimate ok=%d reason %d\n%s\n",ok,(int)l.impedance.reason,l.impedance.model->error);
  for(int i=0;i<6;i++){static const int d[]={-2000,-200,0,2,20,200};CpFieldTrace g={.width_lower_nm=84186,.width_upper_nm=57905,.thickness_nm=35000,.ground_gap_nm=20734+d[i],.lower={{288827,4.3}},.lower_count=1,.coat={10367,10367,3.8}};cp_field_line(&g,&w,&l);printf("35 um gap %d: %.3f (%.3f to %.3f) ohm value=%d reason %d\n",g.ground_gap_nm,l.impedance.value,l.impedance.low,l.impedance.high,l.impedance.has_value,(int)l.impedance.reason);}
  return 0;}
 double s=.3;for(int i=0;i<900;i++){CpFieldTrace n=t;n.width_lower_nm=j(n.width_lower_nm,s);n.width_upper_nm=j(n.width_upper_nm,s);n.thickness_nm=j(n.thickness_nm,s);n.pair_gap_nm=j(n.pair_gap_nm,s);n.ground_gap_nm=j(n.ground_gap_nm,s);n.lower[0].thickness_nm=j(n.lower[0].thickness_nm,s);n.upper[0].thickness_nm=j(n.upper[0].thickness_nm,s);
  if(n.width_lower_nm<30000||n.width_upper_nm<30000||n.thickness_nm<10000)continue;
  f=truth(n,&e);if(f<=0)continue;double q=100*(e/f-1);if(q<best){best=q;t=n;}if(i%100==99&&s>.02)s*=.7;}
 printf("%.3f w%d/%d t%d p%d g%d h%d u%d\n",best,t.width_lower_nm,t.width_upper_nm,t.thickness_nm,t.pair_gap_nm,t.ground_gap_nm,t.lower[0].thickness_nm,t.upper[0].thickness_nm);return 0;}
