import re,sys,glob,collections
def parse(p):
    s=open(p,encoding='utf8').read(); 
    syms={};
    # split top-level symbols (one tab)
    for m in re.finditer(r'\n\t\(symbol "([^"]+)"(.*?)(?=\n\t\(symbol "|\Z)',s,re.S):
        n,b=m.group(1),m.group(2)
        e=re.search(r'\(extends "([^"]+)"',b)
        pins=[(x,y,t) for t,x,y in re.findall(r'\(pin (\w+) \w+.*?\(name "([^"]*)".*?\(number "([^"]*)"',b,re.S)]
        syms[n]=(e.group(1) if e else None,pins)
    return syms
if __name__=='__main__':
    for f in sys.argv[1:]:
        by=collections.defaultdict(list)
        S=parse(f)
        for n,(e,p) in S.items():
            q=p or (S[e][1] if e in S else [])
            by[' '.join(f'{b}:{a}' for a,b,t in sorted(q,key=lambda z:(len(z[1]),z[1])))].append(n)
        print('##',f.split('/')[-1])
        for k,v in by.items(): print(len(v),v[:3],k[:400])
