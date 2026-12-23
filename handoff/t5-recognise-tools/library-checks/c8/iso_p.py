import sys,re,subprocess,collections,os
sys.path.insert(0,'/tmp/k/w/c7'); from lib import parse
SHOW='/tmp/k/w/show_prev13'; res=collections.Counter(); seen=set()
ADUM=open('/tmp/k/review6/scratch/b/mee.txt').read().split('U1|',1)[1]
def pads(fp):
    if ':' not in fp: return None
    l,n=fp.split(':'); p=f'/usr/share/kicad/footprints/{l}.pretty/{n}.kicad_mod'
    if not os.path.exists(p): return None
    s=open(p).read(); d={}
    for m in re.finditer(r'\(pad "([^"]*)" (\w+) \w+\s+\(at ([-\d.]+) ([-\d.]+)[^)]*\)\s+\(size ([-\d.]+) ([-\d.]+)',s): d.setdefault(m[1],m.groups()[2:])
    return d
for lib in sys.argv[2:]:
    for n,v in parse(f'/usr/share/kicad/symbols/{lib}.kicad_sym').items():
        key=(tuple(v['pins']),v['fp'])
        if key in seen or not v['pins']: continue
        seen.add(key); P=pads(v['fp'])
        if not P: res['no footprint']+=1; continue
        o=[f'{sys.argv[1]}|{v["fp"].split(":")[1]}|{n}']; g=[0,0]
        for t,nm,no in v['pins']:
            c=re.sub(r'[~{}^ _]','',nm).upper(); net='N_'+no
            if re.fullmatch(r'-VIN|VIN-|GND1?|-IN|IN-|-VI|GNDIN|VSS1|GND1|GNDI|GNDA',c): net='GND'; g[0]+=1
            elif re.fullmatch(r'-VOUT\d?|VOUT-|-OUT|OUT-|-VO|0V|COM|GND2|GNDO|COMMON|GNDISO|GNDB|COMOUT|VSS2|0VOUT|OUTCOM',c): net='GNDISO'; g[1]+=1
            elif re.search(r'^\+?V?IN\+?|^VCC1|^VDD1',c): net='+5V'
            elif re.search(r'OUT|VCC2|VDD2',c): net='+5V_ISO'
            if no not in P: continue
            x,y,w,h=P[no]; q=lambda a:str(int(round(float(a)*1000)))
            o.append(f'.{no}|{nm}|{t}|{net}|{q(x)}|{q(y)}|{q(w)}|{q(h)}')
        if not all(g): res['no two grounds']+=1; continue
        open('t.txt','w').write('\n'.join(o)+'\nU1|'+ADUM)
        out=subprocess.run([SHOW,'t.txt'],capture_output=True,text=True).stdout
        i=[x for x in out.splitlines() if re.match(r'\??isolation '+sys.argv[1]+' ',x)]; u=[x for x in out.splitlines() if x.startswith('isolation U1 ')]
        clr=[x for x in out.splitlines() if 'isolation.clearance' in x]
        ok=len(i)==1 and i[0][0]!='?' and len(u)==1 and clr and f'S:{sys.argv[1]} ' in clr[0] and 'R:GND R:GNDISO' in clr[0]
        res['ok' if ok else 'bad']+=1
        if not ok: print(n,v['fp'],v['desc'][:50],[f'{c}={a}' for t,a,c in v['pins']],'||',i,len(u),out[:0] if out else open('t.txt').read()[:200])
print(res)
