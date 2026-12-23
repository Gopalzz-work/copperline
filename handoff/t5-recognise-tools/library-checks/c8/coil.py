# each pin that has the name of a switch pin gets an inductor: which ICs become a certain converter
import sys,re,subprocess,collections,glob,os
sys.path.insert(0,'/tmp/k/w/c7'); from lib import parse
SHOW='/tmp/k/w/show'; res=collections.Counter()
SKIP='Regulator|Converter|Driver_|Power_|Battery'
for f in sorted(glob.glob('/usr/share/kicad/symbols/*.kicad_sym')):
    lib=os.path.basename(f)[:-10]
    if re.match(SKIP,lib): continue
    seen=set()
    for n,v in parse(f).items():
        key=tuple(v['pins'])
        if key in seen or not key or len(key)<4 or len(key)>900: continue
        seen.add(key)
        P=[(nm,no) for t,nm,no in v['pins'] if re.search(r'^(SW|LX|PH|L|HS|VSW|VLX|AHS|BHS|DCC|VREGLX)',re.sub(r'[~{}^ _]','',nm).upper())]
        if not P or len(P)>12: continue
        o=['U1|QFN-16|X100|s1|0|0|0']
        for t,nm,no in v['pins']:
            c=nm.upper(); net='N_'+no
            if re.search('GND|VSS',c): net='GND'
            elif t=='power_in': net='+3V3'
            o.append(f'.{no}|{nm}|{t}|{net}')
        i=0
        for a,b in zip(P,P[1:]): i+=1; o+=[f'L{i}|L_1|1n',f'.1||passive|N_{a[1]}',f'.2||passive|N_{b[1]}']
        b2=list(o)
        for tag,oo in (('pair',o),('rail',[x for x in b2 if 0] or None)):
            if tag=='rail':
                oo=b2[:1+len(v['pins'])]
                for k,a in enumerate(P): oo+=[f'L{k+1}|L_1|1n',f'.1||passive|N_{a[1]}',f'.2||passive|OUT{k}',f'C{k+5}|C_1|1u',f'.1||passive|OUT{k}','.2||passive|GND']
            oo+=['C1|C_1|1u','.1||passive|+3V3','.2||passive|GND']
            open('t.txt','w').write('\n'.join(oo)+'\n')
            out=subprocess.run([SHOW,'t.txt'],capture_output=True,text=True).stdout
            c=[x for x in out.splitlines() if x.startswith('converter')]
            if c: res[lib,tag]+=1; print(lib,n,tag,len(c),[p for p in P][:4],v['desc'][:50],'|',c[0][:110])
print(res)
