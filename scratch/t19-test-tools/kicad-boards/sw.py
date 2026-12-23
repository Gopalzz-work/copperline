import re,shutil,os
from run1 import *
for b in ['StickHub','Arduino_Mega','STM_Nucleo64_Morpho','BeagleBone-Black-Cape','RaspberryPi-HAT']:
  bd='bd/%s.kicad_pcb'%b;base=fl(chk('out_'+b,bd))
  for a,c in [('F_Cu.gtl','B_Cu.gbl'),('F_Mask.gts','B_Mask.gbs')]:
    W='sww';shutil.rmtree(W,ignore_errors=True);shutil.copytree('out_'+b,W);fs=os.listdir(W)
    p=[x for x in fs if x.endswith(a)][0];q=[x for x in fs if x.endswith(c)][0]
    A=open(W+'/'+p).read();B=open(W+'/'+q).read()
    fa=re.search(r'%TF.FileFunction,[^*]*',A)[0];fb=re.search(r'%TF.FileFunction,[^*]*',B)[0]
    s=lambda t:sorted(re.findall(r'X[^\n]*D0[123]\*',t))
    open(W+'/'+p,'w').write(B.replace(fb,fa));open(W+'/'+q,'w').write(A.replace(fa,fb))
    x=fl(chk(W,bd));print(b,a,'same draws',s(A)==s(B),'detected',x!=base,x if x!=base else '')
