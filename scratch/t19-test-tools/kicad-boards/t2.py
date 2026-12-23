from sim import *
import copy
from multiprocessing import Pool
def rmhole(d,R,name='PTH'):
    p=d+'/x-%s.drl'%name;t=open(p).read().split('\n');k=[i for i,l in enumerate(t) if l.startswith('X')]
    if not k:return False
    i=R.choice(k);del t[i];open(p,'w').write('\n'.join(t));return True
def rmpad(d,R):
    p=d+'/x-F_Cu.gtl';t=open(p).read().split('\n');k=[i for i,l in enumerate(t) if l.endswith('D03*') and t[i-2].startswith('%TO.P')]
    i=R.choice(k);del t[i];open(p,'w').write('\n'.join(t))
def case(seed):
    R=random.Random(seed);w='w/%d'%seed;os.makedirs('w',exist_ok=True);out=[]
    kind=R.choice(['tht','smd','mix','offt','offs','offmix']);data=make(R,{'kind':kind,'samedir':R.random()<.4})
    org=R.choice([(0,0),(100000000,-140000000),(101000000,-139000000),(100123000,-139456000),(102540000,-140000000)])
    write(w,data,org)
    good=(org[0]/1e6,-org[1]/1e6)
    other=R.choice([(0,0),(100,140),(100.3,140.2),(102.54,140),(100,137.46)])
    board(w+'.kicad_pcb',data,good);board(w+'o.kicad_pcb',data,other)
    pads,vias,npth=data
    nh=sum(p.tht for p in pads)+len(vias)
    def look(fault,want):
        for bn,b in(('good',w+'.kicad_pcb'),('other',w+'o.kicad_pcb'),('none',None)):
            j=chk(w,b)
            if 'checks' not in j: out.append((seed,kind,fault,bn,j));continue
            f=fl(j,('drill','connections','copper'));n={x[0]:x[1] for x in nc(j) if x[0] in('drill','connections')}
            det=[(x['check'][:4],x['code'],x['object'],x.get('other')) for x in j['failures'] if x['check'] in('drill','connections')][:4]
            bad=want(f,n,bn)
            if bad or j['stderr'] or j['t']>6: out.append((seed,kind,len(pads),nh,len(npth),fault,bn,'org',org,'oth',other,bad,f,n,det,j['netlist_origin'],round(j['t'],1),j['stderr'][:200]))
    def clean(f,n,b):
        if f:return 'FALSEFAIL'
        if n and not kind.startswith('off'): return 'NOTCHECKED'
        if n and nh and kind.startswith('off'):return 'NC-with-holes'
    look('none',clean)
    if nh:
        os.rename(w+'/x-PTH.drl',w+'.keep')
        def w1(f,n,b):
            if 'drill' not in f:return 'MISSED'
            if 'connections' in f:return 'CONN'
            if 'drill' in f and f['drill'] not in ((nh,2*nh) if b!='none' else (nh,)) and not n.get('drill'):return 'COUNT'
        if npth: look('noPTH',w1)
        os.remove(w+'/x-NPTH.drl') 
        open(w+'/x-NPTH.drl','w').write('M48\n; #@! TF.FileFunction,NonPlated,1,2,NPTH\nFMAT,2\nMETRIC\n%\nG90\nG05\nM30\n')
        look('noPTH,noN',lambda f,n,b:None if 'drill' in f else 'MISSED')
        write(w,data,org);rmhole(w,R)
        def w2(f,n,b):
            if 'drill' not in f:return 'MISSED'
            if b=='none' and f['drill']!=1:return 'COUNT'
        look('1hole',w2)
    write(w,data,org);rmpad(w,R)
    look('1pad',lambda f,n,b:None if (f.get('connections',0)+f.get('copper',0) or 'connections' in n or (b=='none')) and f.get('connections',0)<=2 and not f.get('drill') else 'PAD')
    shutil.rmtree(w)
    for x in(w+'.kicad_pcb',w+'o.kicad_pcb',w+'.keep'):
        if os.path.exists(x):os.remove(x)
    return out
if __name__=='__main__':
    a,b=int(sys.argv[1]),int(sys.argv[2])
    with Pool(3) as p:
        for o in p.imap(case,range(a,b)):
            for x in o:print(*x)
