import sys,re,random
s=open(sys.argv[1]).read();R=random.Random(int(sys.argv[3]))
i0=s.index('(network_out') if '(network_out' in s else 0
H,B=s[:i0],s[i0:]
nets=sorted(set(re.findall(r'\(net (n\d+)',B))); lay=sorted(set(re.findall(r'\(path (l\d+)',B)))
for _ in range(R.choice([1,1,1,2])):
    W=[m for m in re.finditer(r'\(wire\s*\(path (l\d+) (\d+)([\s\d.\-]*)\)(\s*\(type \w+\))?\s*\)',B)]
    V=[m for m in re.finditer(r'\(via (v\d+) (-?\d+) (-?\d+)(\s*\(type \w+\))?\s*\)',B)]
    k=R.random()
    free=[m for m in W if not m[4]] or W; fv=[m for m in V if not m[4]] or V
    if k<.45 and free:
        m=R.choice(free); n=m[3].split(); j=R.randrange(len(n)); n[j]=str(int(float(n[j]))+R.choice([-1,1])*R.choice([500,2000,8000,20000,60000])); new=f'(wire (path {m[1]} {m[2]} '+' '.join(n)+'))'
    elif k<.6 and free: m=R.choice(free); new=f'(wire (path {R.choice(lay)} {m[2]} {m[3]}))'
    elif k<.7 and free: m=R.choice(free); new=''
    elif k<.8 and fv: m=R.choice(fv); new=f'(via {m[1]} {int(m[2])+R.choice([-9000,-3000,3000,9000])} {m[3]})'
    elif k<.87 and fv: m=R.choice(fv); new=''
    elif k<.93 and free: m=R.choice(free); new=f'(wire (path {m[1]} {int(m[2])*R.choice([2,3])} {m[3]}))'
    elif free:
        m=R.choice(free); x=R.choice([q for q in re.finditer(r'\(net (n\d+)',B)]); B=B[:x.end()]+' '+m[0]+B[x.end():]; continue
    else: continue
    B=B[:m.start()]+new+B[m.end():]
open(sys.argv[2],'w').write(H+B)
