import re,subprocess,time
s=open('/tmp/k/wt/engine/src/recognise_name.c').read(); t=s[s.index('pin_rules[PIN_RULES]'):]; t=t[:t.index('};')]
W=sorted({w.rstrip('~*') for x in re.findall(r'"([^"]*)"',t) for w in x.split()})+['COM','COMP','RT','X']
from concurrent.futures import ThreadPoolExecutor
def one(a):
    i,(w,n)=a
    L=['U1|BGA|CHIP','.1|GND|power_in|GND','.2|HO|output|G','.3|FB|input|FB','.4|SW|passive|SW']+[f'.A{k}|{w}|power_in|{n%k if "%" in n else n}' for k in range(8000)]
    L+=['Q1|TO-252|N','.1|G|input|G','.2|D|passive|+48V','.3|S|passive|VRAW','C1|C|1n','.1||passive|VRAW','.2||passive|GND','L1|L_1|1u','.1||passive|VRAW','.2||passive|VO','C2|C|1u','.1||passive|VO','.2||passive|GND','R1|R|5m','.1||passive|VRAW','.2||passive|VX','D1|D|SS34','.1|K|passive|VRAW','.2|A|passive|GND','J1|Conn|X','.1||passive|VO']
    f=f'/tmp/k/w/c10/tq{i%4}_{i}.txt'; open(f,'w').write('\n'.join(L)+'\n')
    a=time.time(); r=subprocess.run(['./c10/shown',f],capture_output=True,text=True,timeout=300); import os; os.remove(f); return time.time()-a,w,n,r.returncode
with ThreadPoolExecutor(4) as e: R=sorted(e.map(one,enumerate([(w,n) for w in W for n in ('VRAW','N%d')])),reverse=True)
print(R[:14],len(R))
