# Eddy currents, general: trace rectangle, grounded rectangles; symmetric or antisymmetric at x=0. L(f)/L(very high f) for Z in air.
import numpy as np, scipy.sparse as sp, scipy.sparse.linalg as la
from eddy import graded,mu,sig
def solve(xs,ys,trace,grounds,odd,f,cells=6):
    d=np.sqrt(2/(2*np.pi*f*mu*sig)); fi=d/cells
    x=graded(xs,fi,0.18,2e-4); y=graded(ys,fi,0.18,2e-4)
    xc=(x[1:]+x[:-1])/2; yc=(y[1:]+y[:-1])/2; dx=np.diff(x); dy=np.diff(y); nx,ny=len(dx),len(dy)
    X,Y=np.meshgrid(xc,yc,indexing='ij'); inr=lambda r:(X>r[0])&(X<r[1])&(Y>r[2])&(Y<r[3])
    tr=inr(trace); gr=np.zeros_like(tr)
    for g in grounds: gr|=inr(g)
    N=nx*ny; idx=np.arange(N).reshape(nx,ny); area=np.outer(dx,dy); I=[];J=[];D=[]
    g=(dy[None,:]/((dx[1:]+dx[:-1])/2)[:,None]).ravel(); a=idx[:-1].ravel(); b=idx[1:].ravel(); I+=[a,b,a,b];J+=[a,b,b,a];D+=[g,g,-g,-g]
    g=(dx[:,None]/((dy[1:]+dy[:-1])/2)[None,:]).ravel(); a=idx[:,:-1].ravel(); b=idx[:,1:].ravel(); I+=[a,b,a,b];J+=[a,b,b,a];D+=[g,g,-g,-g]
    bc=[(idx[-1],dy/(dx[-1]/2)),(idx[:,0],dx/(dy[0]/2)),(idx[:,-1],dx/(dy[-1]/2))]
    if odd: bc.append((idx[0],dy/(dx[0]/2)))
    for a,g in bc: I.append(a);J.append(a);D.append(g)
    om=2*np.pi*f
    I.append(idx.ravel());J.append(idx.ravel());D.append((1j*om*mu*sig*area*(tr|gr)).ravel())
    M=sp.csc_matrix((np.concatenate(D).astype(complex),(np.concatenate(I),np.concatenate(J))),shape=(N,N))
    A=la.spsolve(M,(mu*sig*area*tr).ravel().astype(complex)).reshape(nx,ny)
    cur=(sig*area*tr*(1-1j*om*A)).sum()
    return ((1/cur)/(1j*om)).real*(1 if odd else 0.5)
um=1e-6
def run(name,xs,ys,trace,grounds,odd,f):
    s=lambda v:[q*um for q in v]
    L=[solve(s(xs),s(ys),s(trace),[s(g) for g in grounds],odd,q) for q in (f,)]
    return L[0]
cases={
 'outer w390 t35 h200':([0,195,6000],[-4000,-35,0,200,235,4200],[0,195,200,235],[[0,6000,-35,0]],False),
 'pair w150 g60 t35 h100':([0,30,180,4000],[-3000,-35,0,100,135,3100],[30,180,100,135],[[0,4000,-35,0]],True),
 'ground gap w150 g60 t35 h150':([0,75,135,4000],[-3000,-35,0,150,185,3100],[0,75,150,185],[[0,4000,-35,0],[135,4000,150,185]],False),
 'inner w120 t17 h100/150':([0,60,2500],[-600,-35,0,100,117,267,302,900],[0,60,100,117],[[0,2500,-35,0],[0,2500,267,302]],False),
}
if __name__=='__main__':
    import sys
    for n,(xs,ys,t,g,odd) in cases.items():
        r=[run(n,xs,ys,t,g,odd,f) for f in (1e8,3e8,1e9)]
        print(n," ".join("%.3g:%.2f"%(f,q*1e9) for f,q in zip((1e8,3e8,1e9),r)),"nH/m")
