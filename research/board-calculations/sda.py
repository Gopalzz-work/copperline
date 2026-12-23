# Full wave (spectral domain) of a flat strip or a pair in layers. Compares dispersion with 0.8*size^1.5.
import numpy as np
from scipy.special import jv
from scipy.optimize import brentq
c0=299792458.0; mu0=4e-7*np.pi; e0=1/(mu0*c0*c0)
class Line:
    def __init__(s,w,lower,upper,upper_plane,gap=0.0,even=False,nb=4):
        s.w,s.lower,s.upper,s.up,s.gap,s.even,s.nb=w,lower,upper,upper_plane,gap,even,nb
        H=min(lower[0][0],w)
        # alpha grid: dense at low, to 400/w or 60/h
        amax=max(300/w,30/H); tot=sum(t for t,_ in lower)+sum(t for t,_ in upper)
        n1=np.linspace(0,1,1)
        edges=np.concatenate([[0],np.geomspace(1e-3/(tot+w),amax,60)])
        gx,gw=np.polynomial.legendre.leggauss(12)
        fine=[]
        step=np.pi/(w+gap)/1.0
        for a,b in zip(edges[:-1],edges[1:]):
            k=int(np.ceil((b-a)/step)); fine+=list(np.linspace(a,b,k+1)[:-1])
        fine.append(edges[-1]); fine=np.array(fine)
        h=np.diff(fine); s.al=(fine[:-1,None]+h[:,None]*(gx+1)/2).ravel(); s.wt=(h[:,None]*gw/2).ravel()
        s.basis()
    def basis(s):
        a=s.al*s.w/2; Fz=[];Fx=[]
        if s.gap==0:
            for n in range(s.nb):
                Fz.append((-1)**n*jv(2*n,a)+0j)
                m=n+1; Fx.append((-1)**m*2*m*jv(2*m,a)/a*1j)
        else:
            cen=(s.gap+s.w)/2; ph=np.exp(1j*s.al*cen); sg=1 if s.even else -1
            for n in range(2*s.nb):
                f=(1j)**n*jv(n,a); g=(-1j)**n*jv(n,a) # f(alpha), f(-alpha)
                Fz.append(f*ph+sg*g/ph)
                m=n+1; f=(1j)**(m-1)*m*jv(m,a)/a; g=(-1j)**(m-1)*m*jv(m,a)/a
                Fx.append(f*ph-sg*g/ph)
        s.Fz=np.array(Fz); s.Fx=np.array(Fx)
    def green(s,beta,om):
        k2=s.al**2+beta**2; k0=om/c0
        def side(layers,plane):
            ye=yh=None
            if not plane:
                g=np.sqrt(k2-k0*k0+0j); ye=1j*om*e0/g; yh=g/(1j*om*mu0)
            for t,er in reversed(layers):
                g=np.sqrt(k2-er*k0*k0+0j); a=1j*om*e0*er/g; b=g/(1j*om*mu0); th=np.tanh(g*t)
                if ye is None: ye=a/th; yh=b/th
                else: ye=a*(ye+a*th)/(a+ye*th); yh=b*(yh+b*th)/(b+yh*th)
            return ye,yh
        d=side(s.lower,True); u=side(s.upper,s.up)
        Ze=1/(d[0]+u[0]); Zh=1/(d[1]+u[1])
        nz2=beta**2/k2; nx2=s.al**2/k2; nn=s.al*beta/k2
        return nz2*Ze+nx2*Zh, nn*(Ze-Zh), nx2*Ze+nz2*Zh
    def K(s,beta,om):
        zz,zx,xx=s.green(beta,om)
        A=(s.Fz.conj()*(zz*s.wt))@s.Fz.T; B=(s.Fz.conj()*(zx*s.wt))@s.Fx.T; C=(s.Fx.conj()*(xx*s.wt))@s.Fx.T
        return np.block([[A,B],[B.conj().T*(-1) if False else (s.Fx.conj()*(zx*s.wt))@s.Fz.T,C]])/np.pi  # one side times two / 2pi
    def solve(s,f):
        om=2*np.pi*f; k0=om/c0
        emax=max(e for _,e in s.lower+s.upper) if s.upper else max(e for _,e in s.lower)
        def h(ee):
            M=s.K(k0*np.sqrt(ee),om); M=M*(1j) # should be Hermitian
            M=(M+M.conj().T)/2; ev=np.linalg.eigvalsh(M); return ev
        emin=min(e for _,e in s.lower+s.upper) if s.up else 1.0
        grid=np.linspace(max(emin,1)*(1-1e-9)+1e-6,emax*(1+1e-9)-1e-9,60)
        def det(ee):
            M=s.K(k0*np.sqrt(ee),om)*1j; M=(M+M.conj().T)/2
            return np.linalg.slogdet(M)[0].real*1.0, M
        # number of positive eigenvalues changes at the mode; use the eigenvalue that crosses zero
        n0=(h(grid[-1])>0).sum(); lo=None
        best=None
        for a,b in zip(grid[:-1][::-1],grid[1:][::-1]):
            if (h(a)>0).sum()!=(h(b)>0).sum():
                best=(a,b);break
        if best is None: return None
        a,b=best; na=(h(a)>0).sum()
        for _ in range(60):
            m=(a+b)/2
            if (h(m)>0).sum()==na: a=m
            else: b=m
            if b-a<1e-12*b: break
        ee=(a+b)/2
        M=s.K(k0*np.sqrt(ee),om)*1j; M=(M+M.conj().T)/2
        w,V=np.linalg.eigh(M); J=V[:,np.argmin(abs(w))]
        d=1e-5; be=k0*np.sqrt(ee)
        dK=(s.K(be*(1+d),om)-s.K(be*(1-d),om))/(2*d*be)
        P4=abs(J.conj()@dK@J)
        I=J[0]*np.pi*0+J[0]  # FT at alpha=0 of the first basis = 1 per strip
        # J_tilde(0)= J[0] per strip
        Z=0.5*P4/abs(I)**2/ (1 if s.gap==0 else 1)
        return ee,Z
if __name__=='__main__':
    um=1e-6
    L=Line(390*um,[(200*um,4.3)],[],False)
    for f in (1e8,1e9,1e10,2e10): print(f,L.solve(f))
    L=Line(390*um,[(200*um,4.3)],[(200*um,4.3)],True)
    for f in (1e8,1e9,1e10,2e10): print(f,L.solve(f))
