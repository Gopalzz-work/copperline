import sys,re,subprocess,collections
sys.path.insert(0,'/tmp/k/w/c7'); from lib import parse
S='/tmp/k/w/show'; R=collections.Counter()
def cl(n): return re.sub(r'[~{}_^ ]','',n).upper()
seen=set()
for lib in sys.argv[1:]:
  for n,v in parse(f'/usr/share/kicad/symbols/{lib}.kicad_sym').items():
    k=tuple(v['pins'])
    if k in seen or not k: continue
    seen.add(k)
    N=[(t,cl(x),x,no) for t,x,no in v['pins']]
    g=[c for t,c,_,_ in N if re.fullmatch(r'(H|DG?|C)?GATE1?|GATE[A-Z]|OUT|DRV|G|GD|PGATE|DO|CO',c)]
    if not g: continue
    G=[x for x in g if 'GATE' in x][:1] or g[:1]
    if not re.search('ot.?[Ss]wap|deal|OR|protect|switch|surge|urrent|imit|voltage',v['desc']) : R['other']+=1; continue
    for P in (0,1):
     for div in ('VSW','VLOAD','-'):
      for cap in (0,1):
        L=[]; fb=0
        for t,c,x,no in N:
            net='N'+no
            if re.search(r'GND|^VSS|^EP|^PAD|^COM$|^VEE',c): net='GND'
            elif c==G[0]: net='G'
            elif re.fullmatch(r'V?FB1?|ADJ|PGSET|PGD?FB',c) and div!='-': net='FB'; fb=1
            elif re.fullmatch(r'SENSE1?-?|SNS-?|SENSEN|CS-?|ISENSE|SENSEM|VSENSE',c): net='SN'
            elif re.fullmatch(r'VCC|VDD|VIN1?|IN1?|V\+|VS|SENSE\+|SENSEP|SNS\+|A|ANODE|VB?AT',c): net='+12V'
            elif re.fullmatch(r'V?OUT1?|SOURCE|SRC|S|K|C|CATHODE|DRAIN',c): net='VSW'
            L.append(f'.{no}|{x}|{t}|{net}')
        if div!='-' and not fb: continue
        s,d=('SN','VSW') if P else ('VSW','SN')
        o=['U1|SOIC|X']+L+['R1|R_2512|5m','.1||passive|+12V','.2||passive|SN','Q1|SO8|Si7','.4|G|input|G',f'.5|D|passive|{d}',f'.1|S|passive|{s}','D1|D_SMB|SS34','.1|K|passive|VSW','.2|A|passive|GND','L1|L_1|1u','.1||passive|VSW','.2||passive|VLOAD','C1|C|100u','.1||passive|VLOAD','.2||passive|GND','C2|C|1u','.1||passive|+12V','.2||passive|GND']
        if fb: o+=['R4|R|100k',f'.1||passive|{div}','.2||passive|FB','R5|R|10k','.1||passive|FB','.2||passive|GND']
        if cap: o+=['C7|C|1u','.1||passive|VSW','.2||passive|GND']
        open('/tmp/k/w/c10/h.txt','w').write('\n'.join(o)+'\n')
        x=subprocess.run([S,'/tmp/k/w/c10/h.txt'],capture_output=True,text=True).stdout
        c=re.search(r'^converter',x,re.M); q=re.search(r'^gate_driver',x,re.M)
        R[('P' if P else 'N',div,cap,'conv' if c else '-','gate' if q else '-')]+=1
        if c or (q and div!='-'): print(lib,n,'P' if P else 'N',div,cap,bool(c),bool(q),v['desc'][:60],' '.join(c for _,c,_,_ in N)[:200])
for k,x in sorted(R.items(),key=str): print(k,x)
