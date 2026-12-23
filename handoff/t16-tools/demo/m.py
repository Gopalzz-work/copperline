import pcbnew,random,subprocess,sys
b=pcbnew.LoadBoard('/root/kisrc/demos/cm5_minima/CM5_MINIMA_3.kicad_pcb')
ns=b.GetDesignSettings().m_NetSettings
random.seed(int(sys.argv[1])); N=int(sys.argv[2])
nc=pcbnew.NETCLASS('X'); nc.SetClearance(123457); ns.SetNetclass('X',nc)
A=['a','b','A','B','C','1','2','/','+','-','_','.','~','é',' ']
T=['*','?','+','.','.*','(',')','|','[AB]','[^A]','[A-C]','[B-A]','[]A]','^','$','\\+','\\.','\\d','\\w','\\d+','{2}','{1,2}','[1..2]','(A|B)','(1|2)','(A)','{slash}','~{A}','??','*?','++','[','{A B}','\\']
def name(): return ''.join(random.choice(A) for _ in range(random.randint(1,6)))
def pat():
    r=random.random()
    if r<.5:
        n=list(name())
        for _ in range(random.randint(1,3)): n.insert(random.randint(0,len(n)),random.choice(T))
        return ''.join(n)
    return ''.join(random.choice(A[:6]+T) for _ in range(random.randint(1,6)))
q=[];o=[]
for i in range(N):
    p=pat()
    ns.ClearNetclassPatternAssignments(); ns.SetNetclassPatternAssignment(p,'X')
    for k in range(6):
        n=name() if k<4 else p.replace('*','A').replace('?','B').replace('+','A').replace('\\','') if k==4 else random.choice(['AA','AB','1','2','A1','B2','BA'])
        if not n: continue
        ns.ClearCacheForNet(n)
        c=ns.GetEffectiveNetClass(n)
        q.append((p,n)); o.append(1 if c.GetClearance()==123457 else 0)
r=subprocess.run(['./m'],input='\n'.join(a+'\t'+c for a,c in q)+'\n',capture_output=True,text=True)
if r.stderr: print(r.stderr[:2000])
g=[int(x) for x in r.stdout.split()]
bad=[(a,x,y) for a,x,y in zip(q,o,g) if y!=2 and x!=y]
print(len(q),'yes',sum(o),'unknown',g.count(2),'bad',len(bad),len(g))
for x in bad[:25]: print(x)
