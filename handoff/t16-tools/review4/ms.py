from lib import *
import rnd,random,re
BAD={'shorting_items','items_not_allowed','tracks_crossing'}
def sig(d): return collections.Counter(v['type'] for v in d['violations'] if v['type'] in BAD)
def one(s):
    out=[]; R=random.Random(s); b,P,L=rnd.gen(R); p=write(f'm/b{s}',b,P,L); d0=drc(p)
    if sig(d0): return s,'inputbad',[]
    sv=f'/tmp/w5/n/sv/{s}'; o,r=route('',p,{'SV':sv,'ROUTER':'/tmp/w5/n/save.sh'},pr=False,to=30000)
    if not o or 'outcome 1' in r: return s,r[-150:].strip(),[]
    acc=0
    for k in range(14):
        o,r=route('',p,{'V':'1','SV':sv,'MS':str(s*100+k),'ROUTER':'/tmp/w5/n/replay.sh'},pr=False)
        if not o: continue
        acc+=1; use={m[1]:int(m[2]) for m in re.finditer(r"net \d+ '(.*)' use (\d+)",r)}
        m=re.search(r'unrouted (\d+)',r); d=drc(o); un=0
        for q in d['unconnected_items']:
            z=re.search(r'\[([^\]]*)\]',q['items'][0]['description'])
            if z and use.get(z[1])==0: un+=1
        if sig(d) or un!=int(m[1]): 
            os.system(f'cp {o} /tmp/w5/n/t/m/bad_{s}_{k}.kicad_pcb; cp {p[:-3]}pro /tmp/w5/n/t/m/bad_{s}_{k}.kicad_pro'); out.append((k,dict(sig(d)),'unr',m[1],'kicad',un))
    return s,'accepted',acc,out
if __name__=='__main__':
    from multiprocessing import Pool
    with Pool(4) as pl:
        for r in pl.imap_unordered(one,range(int(sys.argv[1]),int(sys.argv[2]))): print(*r,flush=True)
