# shielded SDA in slot-field form: strip w, slots g, ground copper to the via fence at x=A, layers below and above
import numpy as np
from scipy.special import jv
from scipy.optimize import brentq
from sda import yload,c0,mu0,e0
class C:
    def __init__(s,w,g,lower,upper,plane,A,nb=5,amax=60):
        s.w=w;s.g=g;s.lower=lower;s.upper=upper;s.plane=plane;s.A=A
        n=int(amax/(g/2)*A/np.pi)+2
        s.al=(np.arange(1,n+1)-0.5)*np.pi/A   # Ez~cos(al x), even Jz
        a=s.al*g/2; xs=w/2+g/2
        e=np.exp(1j*s.al*xs)
        # Ex odd in x: Ex = basis T_n/sqrt at slot, mirrored with - ; FT -> j*real
        s.X=np.array([2*np.imag((1j)**k*e)*jv(k,a) for k in range(nb)])
        # Ez even: sqrt(1-x^2)U_{k-1}
        s.Zz=np.array([2*np.real((1j)**(k-1)*e)*k*jv(k,a)/a for k in range(1,nb+1)])
        s.nb=nb
    def Y(s,be,w):
        kt2=s.al**2+be*be
        yd=yload(s.lower,True,kt2,w); yu=yload(s.upper,s.plane,kt2,w)
        Ye=yd[0]+yu[0]; Yh=yd[1]+yu[1]
        yzz=np.imag(be*be*Ye+s.al**2*Yh)/kt2; yxx=np.imag(s.al**2*Ye+be*be*Yh)/kt2
        yzx=np.imag(s.al*be*(Ye-Yh))/kt2
        return yzz,yxx,yzx
    def K(s,be,w):
        yzz,yxx,yzx=s.Y(be,w); W=1/s.A
        A=(s.X*yxx*W)@s.X.T; B=(s.X*yzx*W)@s.Zz.T; D=(s.Zz*yzz*W)@s.Zz.T
        return np.block([[A,B],[B.T,D]])
    def sig(s,be,w):
        k=s.K(be,w); d=1/np.sqrt(np.abs(np.diag(k))); m=k*d[:,None]*d
        return 1/np.linalg.inv(m)[0,0]
    def solve(s,f,n0=None):
        w=2*np.pi*f;k0=w/c0
        ers=[e for _,e in s.lower]+[e for _,e in s.upper]+([] if s.plane else [1.0])
        lo=k0*np.sqrt(min(ers));hi=k0*np.sqrt(max(ers))
        g=np.linspace(lo*(1+1e-9),hi*(1-1e-9),60);v=[s.sig(b,w) for b in g];roots=[]
        for i in range(len(g)-1):
            if v[i]*v[i+1]<0:
                r=brentq(lambda b:s.sig(b,w),g[i],g[i+1],xtol=1e-13*hi,rtol=1e-13)
                if abs(s.sig(r,w))<1e-5: roots.append(r)
        if not roots: raise ValueError('no root')
        be=roots[-1] if n0 is None else min(roots,key=lambda r:abs(r/k0-n0))
        k=s.K(be,w);d=1/np.sqrt(np.abs(np.diag(k)));m=k*d[:,None]*d
        ev,V=np.linalg.eigh(m);v=V[:,np.argmin(abs(ev))]*d
        dk=(s.K(be*(1+1e-5),w)-s.K(be*(1-1e-5),w))/(2e-5*be)
        q=abs(v@dk@v)      # = 2 * (2P) with both slots
        yzz,yxx,yzx=s.Y(be,w)
        Ex=v[:s.nb]@s.X; Ez=v[s.nb:]@s.Zz
        Jz=yzx*Ex+yzz*Ez   # spectral, cos series coefficient
        x0=np.linspace(s.w/2+0.3*s.g,s.w/2+0.7*s.g,9)
        I=[2/s.A*np.sum(Jz*np.sin(s.al*x)/s.al) for x in x0]
        I=np.mean(I)
        V=v[0]*1.0*2/2     # slot voltage: FT of basis at 0 is 2*V for the mirrored pair (sin) -> V = v0
        P2=q/2             # 2P: q = |v K' v| = 4P... calibrated below with Zpv*Zpi
        return be/k0, P2/I**2, V**2/P2, V/I
if __name__=='__main__':
    L=C(0.2e-3,0.12e-3,[(0.2e-3,4.3)],[],False,0.22e-3+1.2e-3)
    for nb in (3,5,7):
        for am in (40,80):
            L=C(0.2e-3,0.12e-3,[(0.2e-3,4.3)],[],False,0.22e-3+1.2e-3,nb=nb,amax=am)
            print(nb,am,L.solve(1e7))
    from cal import *
    print(show(line(mk(200000,1000,[(200000,4.3)],gg=120000))[1]))
