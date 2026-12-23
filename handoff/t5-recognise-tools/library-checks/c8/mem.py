import sys,re,subprocess,collections,glob,os
sys.path.insert(0,'/tmp/k/w/c7'); from lib import parse
SHOW='/tmp/k/w/show'; res=collections.Counter(); pat=set()
def role(c):
    # returns (kind, lane/bit)
    if m:=re.search(r'(?:^|_)(?:S?DQ)(\d+)$',c): return 'd',int(m[1])
    if m:=re.search(r'(?:DRAM_D|DDR_D|DDR_DQ|EMI_D|DATA)(\d+)$',c): return 'd',int(m[1])
    if m:=re.search(r'DQM(\d)$|DM(\d)$|DMI?(\d)$',c): return 'm',int(next(x for x in m.groups() if x))
    if m:=re.search(r'S?DQSN?(\d)_?(B|N|\+|-|P)?$|DQSN?(\d)?$',c):
        neg=bool(re.search('DQSN|_B$|N$|-$',c)); return ('n' if neg else 'p'),int(m[1] or m[3] or 0)
    return None
for f in sorted(glob.glob('/usr/share/kicad/symbols/*.kicad_sym')):
    lib=os.path.basename(f)[:-10]
    if lib.startswith('Memory'): continue
    seen=set()
    for n,v in parse(f).items():
        key=tuple(v['pins'])
        if key in seen: continue
        seen.add(key); R={}
        for t,nm,no in v['pins']:
            c=re.sub(r'[~{}^ \[\]]','',nm).upper(); r=role(c)
            if r and r not in R.values(): R[no]=r
        bits=[b for k,b in R.values() if k=='d']; st=[b for k,b in R.values() if k=='p']
        if not all(i in bits for i in range(8)) or 0 not in st: continue
        lanes=[l for l in sorted(st) if all(l*8+i in bits for i in range(8))]
        names=tuple(sorted({re.sub(r'\d+','#',nm) for t,nm,no in v['pins'] if no in R}))
        if names in pat: continue
        pat.add(names)
        o=['U1|BGA-300|SOC']
        def net(r): return {'d':f'DDR3_DQ{r[1]}','m':f'DDR3_DM{r[1]}','p':f'DDR3_DQS{r[1]}_P','n':f'DDR3_DQS{r[1]}_N'}[r[0]]
        for t,nm,no in v['pins']:
            c=nm.upper(); o.append(f'.{no}|{nm}|{t}|'+(net(R[no]) if no in R else 'GND' if re.search('VSS|GND',c) else 'N_'+no))
        for k in range(0,len(lanes),2):
            a=lanes[k]; b=lanes[k+1] if k+1<len(lanes) else None
            o+=[f'U{k+2}|FBGA-96|DDR']+[f'.A{i}|DQL{i}|bidirectional|DDR3_DQ{a*8+i}' for i in range(8)]+[f'.B1|DQSL|bidirectional|DDR3_DQS{a}_P',f'.B2|~{{DQSL}}|bidirectional|DDR3_DQS{a}_N',f'.B3|DML|input|DDR3_DM{a}','.B4|VSS|power_in|GND']
            if b is not None: o+=[f'.C{i}|DQU{i}|bidirectional|DDR3_DQ{b*8+i}' for i in range(8)]+[f'.D1|DQSU|bidirectional|DDR3_DQS{b}_P',f'.D2|~{{DQSU}}|bidirectional|DDR3_DQS{b}_N',f'.D3|DMU|input|DDR3_DM{b}']
        open('t.txt','w').write('\n'.join(x.replace('[','<').replace(']','>') if 0 else x for x in o)+'\n')
        out=subprocess.run([SHOW,'t.txt'],capture_output=True,text=True).stdout
        bad=[]
        ms=[x for x in out.splitlines() if 'matching.group' in x]
        for l in lanes:
            x=[m for m in ms if f'S:DDR3_DQ{l*8} ' in m]
            if len(x)!=1: bad.append(f'{l}:{len(x)}'); continue
            for w in [f'DDR3_DQ{l*8+i}' for i in range(8)]+[net((k,l)) for k in 'pnm' if (k,l) in R.values()]:
                if not re.search(rf'S:{w}( |$)',x[0]): bad.append(f'{l}:{w}')
        res['bad' if bad else 'ok']+=1
        print(lib,n,len(lanes),'BAD' if bad else 'ok',names[:12],bad[:6],[x for x in re.findall(r'MISSING (.*)',out)][:2] if bad else '')
print(res)
