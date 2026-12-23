from cpw import *
seed=int(sys.argv[1]); va=float(sys.argv[2]); T=float(sys.argv[3]); two=int(sys.argv[4])
R=np.random.default_rng(seed); t0=time.time(); best=(0,); n=0; bad=0; h=1e-3
def ev(q):
    lw,ls,le,lr,flip,v=q; e=np.exp(le); r=1/(1+np.exp(lr)); lay=None; em=e
    if two:
        e2=max(1,e/two); lay=[(e,h*r),(e2,h*(1-r))] if flip else [(e2,h*r),(e,h*(1-r))]
    w=h*np.exp(lw); s=h*np.exp(ls); c=Cpw(w,s,h,e,v,lay,nx=3,nz=2,amax=25,up=12); size=w+2*h
    m=c.mode(2*np.pi*.004/size/np.sqrt(em),np.sqrt((e+1)/2),.45)
    if not m: return None
    z0=min(m,key=lambda x:abs(x[2]-1)); 
    if abs(z0[2]-1)>.05: return None
    g=z0[0]; M=0; at=0
    for z in (.03,.05,.065,.08,.09,.1):
        rr=c.mode(2*np.pi*z/size/np.sqrt(em),g,.04)
        if not rr: return None
        x=min(rr,key=lambda a:abs(a[0]-g)); g=x[0]; d=abs(x[1]/z0[1]-1)/z**1.5
        if d>M: M=d; at=(z,round(float(x[1]/z0[1]-1),4),round(float(x[0]/z0[0]-1),4),len(rr))
    return M,at
def new(): return [R.uniform(np.log(.2),np.log(8)),R.uniform(np.log(.2),np.log(6)),R.uniform(np.log(1.5),np.log(20)),R.uniform(-2,2),R.integers(2),va if R.random()<.7 or va==1 else R.uniform(1,va)]
while time.time()-t0<T:
    if best[0] and R.random()<.7:
        q=list(best[2]); q[0]=np.clip(q[0]+R.normal(0,.3),np.log(.2),np.log(8)); q[1]=np.clip(q[1]+R.normal(0,.3),np.log(.2),np.log(6)); q[2]=np.clip(q[2]+R.normal(0,.3),np.log(1.5),np.log(20)); q[3]=np.clip(q[3]+R.normal(0,.3),-2,2)
    else: q=new()
    r=ev(q); n+=1
    if r is None: bad+=1; continue
    if r[0]>best[0]: best=(r[0],r[1],q)
q=best[2]; print('via %g two %d n %d bad %d best %.3f'%(va,two,n,bad,best[0]),best[1],'w/h %.2f s/h %.2f e %.2f r %.2f flip %d v %.2f'%(np.exp(q[0]),np.exp(q[1]),np.exp(q[2]),1/(1+np.exp(q[3])),q[4],q[5]))
