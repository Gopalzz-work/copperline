import re,json,subprocess
t=open('/tmp/k/w/c5/run.txt').read()
import sys; sys.path.insert(0,'/tmp/k/w'); import addcases as a
e={}
for n,_,_ in a.C+a.D:
    m=re.search('^FAIL '+re.escape(n)+': ((?!no list|the ob).*)$',t,re.M); 
    if m: e[n]=m.group(1)
    elif n in ('the clock of an SMBus is slow','the pin of an SMBus clock is slow'): e[n]=''
json.dump(e,open('/tmp/k/w/c5/exp.json','w'),indent=1)
