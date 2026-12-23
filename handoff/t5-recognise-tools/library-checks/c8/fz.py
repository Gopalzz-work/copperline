import glob,random,subprocess
from concurrent.futures import ThreadPoolExecutor
fs=glob.glob('/tmp/k/review6/scratch/b/*.txt'); 
def one(k):
    r=random.Random(k); t=[l for f in r.sample(fs,r.randint(1,3)) for l in open(f).read().splitlines() if l.strip()]; o=[]
    for l in t:
        a=l.split('|')
        if l[0]=='.' and len(a)>3:
            if r.random()<.08:a[3]=''
            if r.random()<.05:a[1]=''
            if r.random()<.05:a[3]='GND'
            if r.random()<.05:a[3]=r.choice(['+3V3','SW','CS'])
        elif l[0]!='.' and r.random()<.06: continue
        o.append('|'.join(a))
    p=f'/tmp/k/w/c8/z{k}.txt'; open(p,'w').write('\n'.join(o)+'\n')
    x=subprocess.run(['/tmp/k/w/show',p],capture_output=True,text=True)
    return k,x.returncode,x.stderr[:300]
with ThreadPoolExecutor(4) as e: R=list(e.map(one,range(800)))
import collections;print(collections.Counter((x[1],x[2][:60]) for x in R))
