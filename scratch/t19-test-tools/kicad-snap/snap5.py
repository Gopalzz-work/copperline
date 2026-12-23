import glob,os,subprocess,sys,json
from concurrent.futures import ThreadPoolExecutor
W='/path/to/work/k'; P=['/home/user/copperline/profiles/fab-jlcpcb.json']*2
bs=[b for b in glob.glob(W+'/x/*/*.kicad_pcb') if os.path.isdir(os.path.dirname(b)+'/p')]
def view(c,p,b):
    d=json.loads(subprocess.run([c,'check','package',os.path.dirname(b)+'/p','--profile',p,'--board',b],capture_output=True,text=True).stdout)
    return (d['failures_total'],sorted((f['check'],f['code'],f.get('object') or '',f.get('measured') or 0) for f in d['failures'])) if d['failures_total']<=len(d['failures']) else d['failures_total'],{(n['check'],n['reason'],n.get('object')) for n in d['not_checked']},[(c['check'],c['state'],c['examined'],c.get('least')) for c in d['checks']]
def one(b):
    r=[view(sys.argv[1+i],P[i],b) for i in (0,1)]
    return b,[k for k in range(3) if r[0][k]!=r[1][k]],r
with ThreadPoolExecutor(4) as ex: R=list(ex.map(one,bs))
from collections import defaultdict
print(len(R),'boards'); G=defaultdict(list)
def flat(v):
    o=[]
    for y in v:
        if isinstance(y,(set,list)): o+=[x for x in flat(y)]
        else: o.append(y)
    return o
for b,d,r in R:
    n=os.path.basename(b); a,c=[ [repr(x) for x in flat(v)] for v in r]
    for s,p,q in(('-',a,c),('+',c,a)):
        for t in p:
            if t not in q: G[s+t[:40]].append((n,t))
for k,v in sorted(G.items()): print(k,len(v),v[:3])
