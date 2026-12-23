import sys; sys.path.insert(0,'.')
from sda import *
import warnings; warnings.filterwarnings('ignore')
seed=int(sys.argv[1]); lo,hi=float(sys.argv[2]),float(sys.argv[3]); sd=float(sys.argv[4]); T=float(sys.argv[5])
R=np.random.default_rng(seed); t0=time.time(); best=(0,); n=0; bad=0
def ev(q):
    lw,lr,le,flip,e,G,S=q; b=1e-3; w=b*np.exp(lw); r=1/(1+np.exp(lr)); e1,e2=(e*le,e) if flip else (e,e*le)
    size=w+2*b*r+b*(1-r); p=Pair(w,G*b,b*r,b*(1-r),e1,e2,S*b,nz=4,nx=3,amax=60)
    # quasi static start value
    z0=run(p,size,max(e1,e2),(0.004,),g0=np.sqrt((e1+e2)/2*.98))[0]
    if z0[1] is None: return None
    g=z0[1]; m=0; at=0
    for z in (.03,.05,.065,.08,.09,.1):
        k0=2*np.pi*z/size/np.sqrt(max(e1,e2)); rr=p.mode(k0,g,.03)
        if not rr: return None
        x=min(rr,key=lambda a:abs(a[0]-g)); g=x[0]; v=abs(x[1]/z0[2]-1)/z**1.5; d=abs(x[0]/z0[1]-1)/z**1.5
        if max(v,d)>m: m=max(v,d); at=(z,round(x[1]/z0[2]-1,4),round(x[0]/z0[1]-1,4),len(rr))
    return m,at
def new(): return [R.uniform(np.log(.03),np.log(4)),R.uniform(-3,3),R.uniform(1/3,1),R.integers(2),R.choice([1.0,3,4.3,10])*1.0,R.uniform(lo,hi),R.choice([sd,sd*R.uniform(.2,1)])]
while time.time()-t0<T:
    if best[0] and R.random()<.7:
        q=list(best[2]); q[0]=np.clip(q[0]+R.normal(0,.3),np.log(.03),np.log(4)); q[1]=np.clip(q[1]+R.normal(0,.4),-3.5,3.5); q[2]=np.clip(q[2]+R.normal(0,.05),1/3,1); q[5]=np.clip(q[5]+R.normal(0,.1*(hi-lo)),lo,hi); q[6]=np.clip(q[6]+R.normal(0,.3),.2,sd)
    else: q=new()
    if q[4]*q[2]<1: q[4]=1/q[2]
    r=ev(q); n+=1
    if r is None: bad+=1; continue
    if r[0]>best[0]: best=(r[0],r[1],q)
print('gap %g-%g side %g n %d bad %d best %.3f'%(lo,hi,sd,n,bad,best[0]),best[1],'w/b %.3f h1/b %.3f ratio %.2f lowerlow %d e %.2f gap %.2f side %.2f'%(np.exp(best[2][0]),1/(1+np.exp(best[2][1])),*best[2][2:]))
