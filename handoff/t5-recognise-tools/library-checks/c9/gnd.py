import sys,glob,re,collections
sys.path.insert(0,'/tmp/k/w/c7'); from lib import parse
W=re.compile(r'^(GND|VSS|PVSS|AVSS|DVSS|AGND|DGND|PGND|SGND|CGND|EGND)|^(0V|GROUND|EARTH|COM)$')
C=collections.defaultdict(set)
for f in glob.glob('/usr/share/kicad/symbols/*.kicad_sym'):
    if re.search('Connector|MCU|power|Mechan',f): continue
    try: S=parse(f)
    except Exception: continue
    for n,v in S.items():
        for t,p,no in v['pins']:
            q=re.sub(r'[~{}_]','',p.upper())
            if re.search('GND|VSS|GROUND|COM$',q) and not any(W.search(x) for x in re.split(r'[/ ,()]',q)): C[q].add(n)
for k,v in sorted(C.items(),key=lambda x:-len(x[1])): print(k,len(v),sorted(v)[:3])
