import os,sys
os.environ["OMP_NUM_THREADS"]="1"
import numpy as np,warnings
warnings.filterwarnings("ignore")
from sda import *
from concurrent.futures import ProcessPoolExecutor
um=1e-6; h=200*um
class Wall(Line):
    def __init__(s,*a,wall=1.0,**k):
        super().__init__(*a,**k)
        am=s.al.max(); odd=s.gap>0 and not s.even
        n=np.arange(1,int(am*wall/np.pi)+2); s.al=(n if odd else n-0.5)*np.pi/wall; s.wt=np.full(len(n),np.pi/wall); s.basis()
def build(p,kind,R):
    w=h*np.exp(p[0]); c=p[1:4]; c=c.min()+(c-c.min())*min(1,np.log(R)/max(np.ptp(c[:3] if ('m' in kind or 'i' in kind) else c[:2]),1e-9)) if R else c
    e=np.exp(c); x=p[4]; m=h*np.exp(p[5]); g=h*np.exp(p[6])
    low=[(h*x,e[0]),(h*(1-x),e[1])]; up=[(m,e[2])] if ('m' in kind or 'i' in kind) else []; gap=g if 'p' in kind else 0; even='e' in kind
    ac=(2*w+gap if even else w); size=ac+2*h+(m if up else 0); em=max(t[1] for t in low+up)
    if 'i' in kind: L=Wall(w,low,up,True,gap,even,nb=3,wall=(w+gap/2 if gap else w/2)+WALL*(h+m))
    else: L=Line(w,low,up,False,gap,even,nb=3)
    return L,c0/np.sqrt(em)/size
def ratio(p,kind,R,s=0.1):
    L,f1=build(p,kind,R)
    s0=L.solve(2e-3*f1); x=L.solve(s*f1)
    if s0 is None or x is None: return 0
    return abs(x[1]/s0[1]-1)/s**1.5, abs(np.sqrt(x[0]/s0[0])-1)/s**1.5
WALL=2.0
lo=np.array([np.log(.01),0,0,0,.02,np.log(.01),np.log(.1)]); hi=np.array([np.log(30),np.log(20),np.log(20),np.log(20),.97,np.log(20),np.log(5)])
def climb(a):
    kind,R,seed,wall=a; global WALL; WALL=wall; r=np.random.default_rng(seed)
    P=r.uniform(lo,hi,(12,7)); v=[ratio(p,kind,R) for p in P]; v=[max(q) if q else 0 for q in v]; i=int(np.argmax(v)); bp,best=P[i],v[i]; s=0.25
    for k in range(70):
        q=np.clip(bp+r.normal(0,s,7)*(hi-lo),lo,hi); z=ratio(q,kind,R); z=max(z) if z else 0
        if z>best: bp,best=q,z
        else: s=max(s*0.95,0.02)
    L,_=build(bp,kind,R)
    return best,L.w/h,[(round(t/h,2),round(x,1)) for t,x in L.lower],[(round(t/h,2),round(x,1)) for t,x in L.upper],round(L.gap/h,2),np.round(ratio(bp,kind,R),3)
if __name__=='__main__':
    wall=float(sys.argv[3]) if len(sys.argv)>3 else 2.0
    for kind in sys.argv[1].split(','):
      for R in [float(x) for x in sys.argv[2].split(',')]:
        with ProcessPoolExecutor(4) as ex: Q=sorted(ex.map(climb,[(kind,R,i,wall) for i in range(8)]),key=lambda t:-t[0])
        print(kind,R,[round(float(t[0]),2) for t in Q],Q[0],flush=True)
