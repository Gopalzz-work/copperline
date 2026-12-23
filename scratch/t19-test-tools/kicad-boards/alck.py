from flt import *
from collections import Counter
OLD=D+'/r15old_copperline';st=Counter()
import re
def bad(j):
  f=fails(j)
  if isinstance(f,str): return f
  return {k:v for k,v in f.items() if k[0] in('drill','connections','copper','files')}
def state(j): return {c['check']:c['state'] for c in j['checks'] if c['check'] in('drill','connections')}
for i in range(1,81):
  d='al_%d'%i;b='al%d.kicad_pcb'%i
  if not os.path.isdir(d): continue
  for tag,bb in(('board',b),('none',None),('m.3',shift(b,.3,.1)),('m2.54',shift(b,2.54,0,'tmp2.kicad_pcb')),('zero',shift(b,-300,-300,'tmp3.kicad_pcb'))):
    jn,jo=chk(d,bb),chk(d,bb,OLD)
    n,o=bad(jn),bad(jo);st[tag,'new','FAIL' if n else state(jn)['connections']]+=1;st[tag,'old','FAIL' if o else state(jo)['connections']]+=1
    if n: print(i,tag,n,'old',o)
for k,v in sorted(st.items()):print(k,v)
