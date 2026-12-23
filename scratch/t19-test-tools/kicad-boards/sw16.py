import re
from flt import *
OLD=D+'/r15old_copperline'
from collections import Counter
stat=Counter()
def clean(i): pass
def near(i):  # move one pad by 0.5-1.0 of ~1 mm
  a=g('*F_Cu*');x=open(a).read().split('\n');k=[n for n,l in enumerate(x) if l.endswith('D03*')]
  n=R.choice(k);x[n]=re.sub(r'X(-?\d+)',lambda m:'X%d'%(int(m[1])+R.choice([-1,1])*R.randrange(500000,1100000)),x[n]);open(a,'w').write('\n'.join(x))
fns=[clean,nodrl,nonpth,swap,foreign,delpad,movepad,near,nocu,nobcu,rowswap]
for i in range(1,91):
  d='../review13/or_%d'%i
  if not os.path.exists(d+'.log'): continue
  for fn in fns:
    fresh(d)
    try: fn(i)
    except (IndexError,OSError): continue
    for b in(None,'../review13/r%d.kicad_pcb'%i):
      jn=chk(T,b);n=sel(jn);o=sel(chk(T,b,OLD))
      kind='fail' if (n[0] and not isinstance(n[0],str)) else 'nc' if n[1] else 'pass'
      ko='fail' if (o[0] and not isinstance(o[0],str)) else 'nc' if o[1] else 'pass'
      stat[fn.__name__,'board' if b else 'none',kind,'old '+ko]+=1
      if n!=o or (fn is clean and kind=='fail') : print(fn.__name__,i,'board' if b else 'none',n,'  OLD',o,flush=True)
for k,v in sorted(stat.items()): print(k,v)
