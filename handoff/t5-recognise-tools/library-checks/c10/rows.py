import sys,glob,re,os,collections
sys.path.insert(0,'/tmp/k/w/c7'); from lib import parse
R=re.compile(r'\(pad "([^"]*)" (\w+) \w+\s+\(at ([-\d.]+) ([-\d.]+)')
def pads(p):
    d={}
    for m in R.finditer(open(p).read()):
        if m[1]: d.setdefault(m[1],(round(float(m[3])*1000),round(float(m[4])*1000)))
    return list(d.values())
def tie(P):
    best=(0,0,0)
    G=[]
    for v in 0,1:
        s=sorted({p[v] for p in P})
        for a,b in zip(s,s[1:]): G.append((b-a,v,a))
    if not G: return None
    w=max(G,key=lambda g:g[0]); oth=[g for g in G if g[1]==w[1] and g[2]!=w[2] and g[0]*4>w[0]*3]
    return w[0]>=2500 and bool(oth), w
cache={}
for lib in glob.glob('/usr/share/kicad/symbols/*.kicad_sym'):
    n0=os.path.basename(lib)[:-10]
    if n0.startswith('Connector') or n0 in('Switch','Mechanical','Jumper'): continue
    try: S=parse(lib)
    except Exception: continue
    for n,v in S.items():
        fp=v.get('fp','')
        if ':' not in fp: continue
        l,f=fp.split(':'); p=f'/usr/share/kicad/footprints/{l}.pretty/{f}.kicad_mod'
        if not os.path.exists(p): continue
        if p not in cache: 
            P=pads(p); cache[p]=(len(P),tie(P) if 4<=len(P)<=64 else None)
        c=cache[p]
        if c[1] and c[1][0]: print(n0,n,f,c[1][1])
