import numpy as np, sys, time
from scipy.special import jv
from scipy.optimize import brentq
mu0=4e-7*np.pi; e0=8.8541878128e-12; c0=1/np.sqrt(mu0*e0)
def cots(k2,h):  # returns ky*cot(ky h) real, for k2=ky^2 any sign
    k=np.sqrt(np.abs(k2)); x=np.minimum(k*h,300)
    return np.where(k2>=0,k/np.tan(np.maximum(x,1e-9)),k/np.tanh(np.maximum(x,1e-9)))
class Pair:  # odd mode: electric walls at x=0 and x=L
    def __init__(s,w,g,b1,b2,e1,e2,side,nz=5,nx=4,amax=120):
        s.w,s.h1,s.h2,s.e1,s.e2=w,b1,b2,e1,e2
        L=g/2+w+side; s.L=L; xc=g/2+w/2; n=np.arange(1,int(amax*2/w*L/np.pi)+2); s.al=n*np.pi/L
        a=s.al*w/2; ph=np.exp(1j*s.al*xc)
        s.Tz=np.array([(2/L)*np.imag(ph*1j**k*jv(k,a)) for k in range(nz)])   # normalized so k=0 has I=1
        s.Tx=np.array([(2/L)*np.real(ph*1j**k*(k+1)*jv(k+1,a)/a) for k in range(nx)])
        s.T0=np.array([1/L*0.5 if k==0 else 0 for k in range(nx)])
        s.nz,s.nx=nz,nx
    def G(s,k0,n):
        om=k0*c0; be=n*k0; al=s.al
        def B(al):
            kr=al**2+be**2
            Be=0;Bh=0
            for e,h in((s.e1,s.h1),(s.e2,s.h2)):
                k2=e*k0**2-kr; q=cots(k2,h)
                Be=Be-om*e0*e*q/k2; Bh=Bh-q/(om*mu0)
            return kr,1/Be,1/Bh
        kr,ze,zh=B(al); A=(be**2*ze+al**2*zh)/kr; C=(al**2*ze+be**2*zh)/kr; D=al*be*(ze-zh)/kr
        H=s.L/2; zz=H*(s.Tz*A)@s.Tz.T; xx=H*(s.Tx*C)@s.Tx.T; zx=H*(s.Tz*D)@s.Tx.T
        _,_,z0=B(np.array([0.])); xx=xx+s.L*z0[0]*np.outer(s.T0,s.T0)
        return np.block([[zz,zx],[zx.T,xx]])
    def red(s,k0,n):  # Schur complement for the total current: E for I=1
        G=s.G(k0,n); return G[0,0]-G[0,1:]@np.linalg.solve(G[1:,1:],G[1:,0])
    def mode(s,k0,guess,span=0.03):
        f=lambda n:s.red(k0,n)
        ns=np.linspace(guess*(1-span),guess*(1+span),61); v=[f(n) for n in ns]; r=[]
        for i in range(60):
            if v[i]*v[i+1]<0:
                x=brentq(f,ns[i],ns[i+1],xtol=1e-11)
                if abs(f(x))<1e-3*max(abs(v[i]),abs(v[i+1])): 
                    d=1e-6; dz=(f(x+d)-f(x-d))/(2*d*k0); r.append((x,abs(dz)/2))
        return r
def run(p,size_len,emax,steps=(0.002,0.02,0.04,0.06,0.07,0.08,0.09,0.1),g0=None):
    out=[]; g=g0
    for z in steps:
        k0=2*np.pi*z/size_len/np.sqrt(emax)
        r=p.mode(k0,g,0.35 if not out else 0.03)
        if not r: out.append((z,None,None)); continue
        x=min(r,key=lambda q:abs(q[0]-g)) if out else max(r,key=lambda q:-abs(q[0]-g)); g=x[0]; out.append((z,x[0],x[1],len(r)))
    return out
if __name__=='__main__':
    p=Pair(0.2e-3,2e-3,.3e-3,.3e-3,4.,4.,3*.6e-3); print('homog',run(p,1.1e-3,4,g0=2.0)[:2], run(p,1.1e-3,4,g0=2.0)[-1])
    # exact zero-thickness stripline
    from scipy.special import ellipk
    k=1/np.cosh(np.pi*.2/(2*.6)); print('exact',30*np.pi/2*ellipk(1-(k*k))**1/ellipk(1-(1-k*k)) if 0 else 30*np.pi/2*ellipk(k*k)/ellipk(1-k*k), 30*np.pi/2*ellipk(1-k*k)/ellipk(k*k))
