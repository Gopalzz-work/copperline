import numpy as np
from scipy.special import jv
from scipy.optimize import brentq
c0=299792458.0; mu0=4e-7*np.pi; e0=1/(mu0*c0**2)
gx,gw=np.polynomial.legendre.leggauss(12)
def yload(layers,plane,kt2,w):
    # layers from strip outwards; returns (Ye,Yh)/ (scaled: Ye=j w e/g -> we use Ye/(j), Yh*(j))
    # TM: Y=j w e/g ; TE: Y=g/(j w mu) = -j g/(w mu)
    k0=w/c0
    top=None
    seq=list(layers)
    if not plane:
        g=np.sqrt(kt2-k0*k0+0j); Ye=1j*w*e0/g; Yh=g/(1j*w*mu0)
    else: Ye=None
    for (h,er) in seq[::-1]:
        g=np.sqrt(kt2-er*k0*k0+0j)
        y1=1j*w*e0*er/g; y2=g/(1j*w*mu0)
        t=np.tanh(g*h)
        if Ye is None:
            Ye=y1/t; Yh=y2/t
        else:
            Ye=y1*(Ye+y1*t)/(y1+Ye*t); Yh=y2*(Yh+y2*t)/(y2+Yh*t)
    return Ye,Yh
class Line:
    def __init__(s,w,lower,upper,plane,gap=0.0,mode='single',wall=None,nb=4,amax=60):
        s.w=w; s.lower=lower; s.upper=upper; s.plane=plane; s.gap=gap; s.mode=mode; s.wall=wall
        H=sum(h for h,_ in lower)+sum(h for h,_ in upper)+w+gap
        hw=w/2
        amx=amax/hw
        if wall is None:
            step=np.pi/ (hw if mode=='single' else (w+gap+hw))
            ed=[0.0]; a=1e-3/H
            while a<step: ed.append(a); a*=1.6
            n=int(np.ceil((amx-ed[-1])/step))
            ed=np.concatenate([ed,ed[-1]+step*np.arange(1,n+1)])
            mid=(ed[1:]+ed[:-1])/2; hl=(ed[1:]-ed[:-1])/2
            s.al=(mid[:,None]+hl[:,None]*gx).ravel(); s.wt=(hl[:,None]*gw).ravel()/np.pi
        else:
            n=int(amx*wall/np.pi)+1
            k=np.arange(1,n+1)
            s.al=(k-0.5)*np.pi/wall if mode!='odd' else k*np.pi/wall
            s.wt=np.full(n,1.0/wall)
        a=s.al*hw
        if mode=='single':
            s.Z=np.array([jv(2*m,a) for m in range(nb)]); s.F=np.array([2*m*jv(2*m,a)/a for m in range(1,nb)])
            s.I0=np.array([1.0]+[0]*(nb-1))
        else:
            sc=(w+gap)/2; e=np.exp(1j*s.al*sc)
            f=(np.real if mode=='even' else np.imag)
            s.Z=np.array([2*f((1j)**n*e)*jv(n,a) for n in range(nb+2)])
            g=(np.imag if mode=='even' else np.real)
            s.F=np.array([2*g((1j)**(n-1)*e)*n*jv(n,a)/a for n in range(1,nb+2)])
            s.I0=np.array([2.0 if mode=='even' else 1.0]+[0]*(nb+1))
        s.off=-1.0
    def K(s,be,w):
        kt2=s.al**2+be*be
        yd=yload(s.lower,True,kt2,w); yu=yload(s.upper,s.plane,kt2,w)
        Ze=1/(yd[0]+yu[0]); Zh=1/(yd[1]+yu[1])
        gzz=np.imag(be*be*Ze+s.al**2*Zh)/kt2; gxx=np.imag(s.al**2*Ze+be*be*Zh)/kt2
        gzx=np.imag(s.al*be*(Ze-Zh))/kt2
        W=s.wt
        A=(s.Z*(gzz*W))@s.Z.T; B=(s.Z*(gzx*W))@s.F.T; D=(s.F*(gxx*W))@s.F.T
        return np.block([[A,-B],[-B.T,D]])
    def sig(s,be,w):
        k=s.K(be,w); d=1/np.sqrt(np.abs(np.diag(k))); m=k*d[:,None]*d
        # schur onto first element: 1/(inv)[0,0]
        return 1.0/np.linalg.inv(m)[0,0]
    def solve(s,f):
        w=2*np.pi*f; k0=w/c0
        ers=[e for _,e in s.lower]+[e for _,e in s.upper]+([] if s.plane else [1.0])
        lo=k0*np.sqrt(min(ers)); hi=k0*np.sqrt(max(ers))
        if hi/lo<1+1e-9: be=lo
        else:
            g=np.linspace(lo*(1+1e-9),hi*(1-1e-9),25)
            v=[s.sig(b,w) for b in g]
            roots=[]
            for i in range(len(g)-1):
                if v[i]*v[i+1]<0:
                    r=brentq(lambda b:s.sig(b,w),g[i],g[i+1],xtol=1e-13*hi,rtol=1e-13)
                    if abs(s.sig(r,w))<1e-5: roots.append(r)
            if not roots: raise ValueError('no root')
            be=roots[-1]
        k=s.K(be,w); d=1/np.sqrt(np.abs(np.diag(k))); m=k*d[:,None]*d
        ev,V=np.linalg.eigh(m); v=V[:,np.argmin(abs(ev))]*d
        dk=(s.K(be*(1+1e-5),w)-s.K(be*(1-1e-5),w))/(2e-5*be)
        I=s.I0@v[:len(s.I0)]
        return be/k0, abs(v@dk@v)/(2*I*I)
def size(L,f):
    H=2*sum(h for h,_ in L.lower)+sum(h for h,_ in L.upper)
    a=L.w if L.mode!='even' else 2*L.w+L.gap
    em=max(e for _,e in L.lower+L.upper)
    return (a+H)*f*np.sqrt(em)/c0
def freq(L,sz): return sz/size(L,1.0)
def ratio(L,sz=0.1,ref=1e-3):
    n0,z0=L.solve(freq(L,ref)); n1,z1=L.solve(freq(L,sz))
    return (z1/z0-1)/sz**1.5,(n1/n0-1)/sz**1.5,z0,n0
if __name__=='__main__':
    L=Line(0.39e-3,[(0.2e-3,4.3)],[],False)
    print(ratio(L)); 
    for nb in (2,3,5): print(nb,Line(0.39e-3,[(0.2e-3,4.3)],[],False,nb=nb).solve(1e8),Line(0.39e-3,[(0.2e-3,4.3)],[],False,nb=nb,amax=200).solve(1e8))
    print(ratio(Line(0.39e-3,[(0.2e-3,4.3)],[],False,wall=20e-3)))
    L=Line(0.1e-3,[(0.3e-3,3.0),(0.7e-3,1.0)],[(0.4e-3,3.0)],False); print('test case',ratio(L), L.solve(6.8e9)[1]/L.solve(6.8e7)[1]-1,L.solve(6.8e9)[0]/L.solve(6.8e7)[0]-1)
