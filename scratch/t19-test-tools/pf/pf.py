import random,os,shutil,subprocess,sys,json,re,time
from concurrent.futures import ProcessPoolExecutor
S='/path/to/work'; F='/home/user/copperline/fixtures/fab/'; PR='/home/user/copperline/profiles/fab-jlcpcb.json'
SETS=[('arcs','fab-arcs.kicad_pcb'),('arcs','fab-arcs.kicad_pcb'),('mini','fab-mini.kicad_pcb'),('margins','fab-margins.kicad_pcb'),('round','fab-round.kicad_pcb'),('pads','fab-pads.kicad_pcb')]
BIG=['0','-1','1','999.9','1000','-1000','2147483647','-2147483648','999999999','1000000000','-1000000000','0.000001','65535','4294967296','1e9','99999999999999999999','360','-0']
def num(m,r): return r.choice(BIG)
def mutate(t,r):
    for _ in range(r.randint(1,3)):
        k=r.randint(0,6)
        if k<=2:
            ms=list(re.finditer(r'-?\d+(\.\d+)?',t))
            if ms: m=r.choice(ms); t=t[:m.start()]+r.choice(BIG)+t[m.end():]
        elif k==3:
            L=t.split('\n'); i=r.randrange(len(L)); L.insert(r.randrange(len(L)),L[i]); t='\n'.join(L)
        elif k==4:
            L=t.split('\n'); del L[r.randrange(len(L))]; t='\n'.join(L)
        elif k==5:
            L=t.split('\n'); i,j=r.randrange(len(L)),r.randrange(len(L)); L[i],L[j]=L[j],L[i]; t='\n'.join(L)
        elif t: i=r.randrange(len(t)); t=t[:i]+chr(r.randrange(1,127))+t[i+1:]
    return t
def job(seed):
    r=random.Random(seed); d=f'{S}/pf/w{seed}'; name,b=SETS[seed%4]
    shutil.copytree(F+name,d+'/p'); fs=[f for f in os.listdir(d+'/p') if not re.search('png|step|pdf',f)]
    shutil.copy(F+b,d+'/b.kicad_pcb'); shutil.copy(r.choice([PR,F+'profile-strict.json']),d+'/pr.json'); shutil.copy(F+'rotations.json',d+'/r.json'); shutil.copy(F+'access.json',d+'/a.json')
    c=[d+'/p/'+f for f in fs]*2+[d+'/b.kicad_pcb',d+'/pr.json',d+'/r.json',d+'/a.json']*3
    for f in r.sample(c,r.randint(1,2)):
        t=open(f,errors='replace').read(); open(f,'w').write(mutate(t,r))
    a=[S+'/san/copperline','check','package',d+'/p','--profile',d+'/pr.json','--rotations',d+'/r.json','--access',d+'/a.json']+(['--board',d+'/b.kicad_pcb'] if r.random()<.8 else [])
    t0=time.time()
    try: p=subprocess.run(a,capture_output=True,timeout=60); bad=''
    except subprocess.TimeoutExpired: return seed,'timeout'
    dt=time.time()-t0
    if p.stderr or p.returncode not in(0,2,3,4): bad=p.stderr.decode(errors='replace')[:400]+str(p.returncode)
    else:
        try: json.loads(p.stdout)
        except Exception as e: bad='json '+str(e)
    if dt>25: bad+=' slow %d'%dt
    if not bad: shutil.rmtree(d)
    return seed,bad
if __name__=='__main__':
    n0=int(sys.argv[1]); T=time.time()+int(sys.argv[2]); n=0
    with ProcessPoolExecutor(4) as ex:
        while time.time()<T:
            for s,b in ex.map(job,range(n0,n0+80)):
                n+=1
                if b: print(s,b,flush=True)
            n0+=80
    print('runs',n)
