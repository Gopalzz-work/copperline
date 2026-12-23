from sim import *
from multiprocessing import Pool
# SMD parts with offset pads, no holes: how often a clean package fails
def one(a):
    kind,seed=a
    R=random.Random(seed);d=make(R,{'kind':kind,'n':R.choice([2,3,4,6,12])});d=(d[0],[],[])
    org=(101000000,-139000000);w='w/q%s%d'%(kind,seed);write(w,d,org)
    board(w+'.kicad_pcb',d,(101,139));board(w+'o.kicad_pcb',d,(101.3,139.2))
    r=[]
    for b in(w+'.kicad_pcb',w+'o.kicad_pcb',None):
        j=chk(w,b);f=fl(j,('drill','connections'));n=[x for x in nc(j) if x[0]=='connections']
        r.append('FAIL' if f else 'NC' if n else 'pass')
    shutil.rmtree(w);os.remove(w+'.kicad_pcb');os.remove(w+'o.kicad_pcb')
    return kind,seed,r
from collections import Counter
c=Counter()
with Pool(3) as p:
    for k,s,r in p.map(one,[(k,s) for k in('offs','offmix','mix','smd') for s in range(150)]):
        for n,x in zip(('good','other','none'),r):c[k,n,x]+=1
for k in sorted(c):print(k,c[k])
