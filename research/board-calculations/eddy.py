# 2-D eddy current solution of a microstrip (half), copper trace and copper plane: L(f) against the lossless L.
import numpy as np, scipy.sparse as sp, scipy.sparse.linalg as la, sys
mu=4e-7*np.pi; sig=1/1.72e-8
def graded(points,first,growth,maxstep):
    out=[points[0]]
    for a,b in zip(points[:-1],points[1:]):
        L=b-a; x=[0.];
        # symmetric grading from both ends
        n=2
        while True:
            s=[min(first*(1+growth)**k,maxstep) for k in range(n)]
            if 2*sum(s)>=L: break
            n+=1
        s=np.array(s+s[::-1]); s*=L/s.sum(); out+=list(a+np.cumsum(s))
    return np.array(out)
def solve(w,t,h,tp,f,W=6e-3,H=4e-3):
    d=np.sqrt(2/(2*np.pi*f*mu*sig)); fi=d/5
    x=graded([0,w/2,W],fi,0.18,3e-4); y=graded([-tp-H,-tp,0,h,h+t,h+t+H],fi,0.18,3e-4)
    xc=(x[1:]+x[:-1])/2; yc=(y[1:]+y[:-1])/2; dx=np.diff(x); dy=np.diff(y); nx,ny=len(dx),len(dy)
    X,Y=np.meshgrid(xc,yc,indexing='ij'); tr=(X<w/2)&(Y>h)&(Y<h+t); pl=(Y>-tp)&(Y<0)
    N=nx*ny; idx=np.arange(N).reshape(nx,ny); area=np.outer(dx,dy)
    I=[];J=[];D=[]
    gx=(dy[None,:]/((dx[1:]+dx[:-1])/2)[:,None]); a=idx[:-1].ravel(); b=idx[1:].ravel(); g=gx.ravel()
    I+=[a,b,a,b];J+=[a,b,b,a];D+=[g,g,-g,-g]
    gy=(dx[:,None]/((dy[1:]+dy[:-1])/2)[None,:]); a=idx[:,:-1].ravel(); b=idx[:,1:].ravel(); g=gy.ravel()
    I+=[a,b,a,b];J+=[a,b,b,a];D+=[g,g,-g,-g]
    # outer boundary A=0 except symmetry x=0
    for a,g in ((idx[-1],dy/(dx[-1]/2)),(idx[:,0],dx/(dy[0]/2)),(idx[:,-1],dx/(dy[-1]/2))): I.append(a);J.append(a);D.append(g)
    cond=(tr|pl); om=2*np.pi*f
    I.append(idx.ravel());J.append(idx.ravel());D.append((1j*om*mu*sig*area*cond).ravel())
    M=sp.csc_matrix((np.concatenate(D).astype(complex),(np.concatenate(I),np.concatenate(J))),shape=(N,N)); lu=la.splu(M)
    # J = sig*(E_i - j om A), curl: -lap A = mu J
    s1=lu.solve((mu*sig*area*tr).ravel().astype(complex)); s2=lu.solve((mu*sig*area*pl).ravel().astype(complex))
    def cur(A,E1,E2,m,E): return (sig*area*m*(E-1j*om*A.reshape(nx,ny))).sum()
    G=np.array([[cur(s1,1,0,tr,1),cur(s2,0,1,tr,0)],[cur(s1,1,0,pl,0),cur(s2,0,1,pl,1)]])
    E=np.linalg.solve(G,np.array([0.5,-0.5]))  # half currents
    Z=E[0]-E[1]
    return Z.real,(Z/(1j*om)).real,(nx,ny)
if __name__=='__main__':
    w,t,h=390e-6,35e-6,200e-6; ca=4.4405
    Lx=mu/ca
    print("L lossless %.2f nH/m"%(Lx*1e9))
    for f in (3.3e7,1e8,2e8,1e9,5e9):
        R,L,n=solve(w,t,h,35e-6,f); d=np.sqrt(2/(2*np.pi*f*mu*sig))
        print("f %.3g depth %.2f um grid %s R %.3f L %.2f nH/m -> Z +%.3f%%"%(f,d*1e6,n,R,L*1e9,100*(np.sqrt(L/Lx)-1)))
