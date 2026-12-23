import numpy as np
# field J=r^(-1/3) around a reentrant corner at 0; copper everywhere except quadrant x>0,y>0 (rotated by phi)
# window side 1, center c, axis parallel. midpoint quadrature with fine polar grid
P=4
nr=400;nt=1440
def table(phi):
    # sample points of plane: use log-ish radial grid to 2.2
    r=np.linspace(0,1,nr+1)**2*2.4; rm=.5*(r[1:]+r[:-1]); 
    # exact integrals over radial cell of r^-1/3 r dr and r^-2/3 r dr
    f1=(3/5)*(r[1:]**(5/3)-r[:-1]**(5/3)); f2=(3/4)*(r[1:]**(4/3)-r[:-1]**(4/3))
    th=(np.arange(nt)+.5)/nt*1.5*np.pi+np.pi/2+phi; dt=1.5*np.pi/nt
    X=np.outer(rm,np.cos(th));Y=np.outer(rm,np.sin(th))
    return X,Y,np.outer(f1,np.full(nt,dt)),np.outer(f2,np.full(nt,dt))
def mean(T,cx,cy,h=.5):
    X,Y,A,B=T; m=(abs(X-cx)<h)&(abs(Y-cy)<h); a=A[m].sum(); return B[m].sum()/a if a>0 else 0
def copper(T,x0,y0,s):
    X,Y,A,B=T; m=(X>x0)&(X<x0+s)&(Y>y0)&(Y<y0+s); return m.any()
for phi in (0,.2,.4,np.pi/4):
    T=table(phi); base=mean(T,0,0); out=[]
    for u in np.arange(4)/4:
        for v in np.arange(4)/4:
            best=0
            for i in range(-3,4):
                for j in range(-3,4):
                    cx=(i+u)/P;cy=(j+v)/P
                    if abs(cx)>.75 or abs(cy)>.75: continue
                    if any(copper(T,cx-a/P,cy-b/P,1/P) for a in(0,1) for b in(0,1)):
                        best=max(best,mean(T,cx,cy))
            out.append(best)
    out=np.array(out); print("phi %.2f centred %.4f  search min %.4f max %.4f  rel %.3f..%.3f"%(phi,base,out.min(),out.max(),out.min()/base,out.max()/base))
