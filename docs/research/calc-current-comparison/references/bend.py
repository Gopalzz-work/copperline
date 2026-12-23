# Highest window mean at the inner corner of a square bend in a track (both arms have width 1).
# Schwarz-Christoffel: dz/dt = K/t sqrt((t+1)/(t-1)), K = 1/pi; density J/J0 = |sqrt((t-1)/(t+1))|.
# z = -K (log((s-1)/(s+1)) + 2 atan s), s = sqrt((t+1)/(t-1)).
import numpy as np, sys
K=1/np.pi
def field(n=700,m=900):
    # samples in the upper half plane around t=-1: t=-1+rho e^{i a}
    lr=np.linspace(np.log(1e-9),np.log(60.),n+1); r=np.exp(lr); rm=np.exp(.5*(lr[1:]+lr[:-1])); a=(np.arange(m)+.5)/m*np.pi
    t=-1+np.outer(rm,np.exp(1j*a)); d=np.outer(.5*(r[1:]**2-r[:-1]**2),np.full(m,np.pi/m))
    q=np.sqrt((t+1)+0j)/np.sqrt((t-1)+0j); s=q
    z=-K*(np.log((s-1)/(s+1))+2*np.arctan(s)); z0=-K*(np.log(np.array(-1+0j)))
    zp=K/t*s; Fp=K/t  # J0=1: F = K ln t (flux 1 per width 1)
    J=abs(Fp/zp)
    return z,z0,J,abs(zp)**2*d,t
z,z0,J,dA,t=field()
# locate the corner: value of z at smallest radius
c=z[0].mean(); z=z-c
sel=abs(z)<1.6
z=z[sel];J=J[sel];dA=dA[sel]
r=abs(z); k=(r<2e-2)&(r>5e-3); print("check J r^(1/3):",(J[k]*r[k]**(1/3)).min(),(J[k]*r[k]**(1/3)).max(),"expected",2**.5*(2**.5/(3*np.pi))**(1/3))
print("area within 0.2:",dA[r<.2].sum(), .75*np.pi*.04)
def mean(x,y,cx,cy,h):
    m=(abs(x-cx)<h)&(abs(y-cy)<h); a=(J*dA)[m].sum(); return (J**2*dA)[m].sum()/a if a>0 else 0,m
def search(W,phi,P=4,n=4):
    zz=z*np.exp(1j*phi); x=zz.real;y=zz.imag; near=r<1.5*W; x=x[near];y=y[near]; JJ=J[near];A=dA[near]
    F=JJ*A;S=JJ*F; out=[]
    q=W/P
    for u in range(n):
        for v in range(n):
            ix=np.floor(x/q-u/n).astype(int)+8; iy=np.floor(y/q-v/n).astype(int)+8
            ok=(ix>=0)&(ix<16)&(iy>=0)&(iy<16)
            f=np.bincount(ix[ok]*16+iy[ok],F[ok],256).reshape(16,16); s=np.bincount(ix[ok]*16+iy[ok],S[ok],256).reshape(16,16)
            best=0
            for i in range(4,13):
                for j in range(4,13):
                    if f[i-1:i+1,j-1:j+1].max()<=0: continue
                    a=f[i-2:i+2,j-2:j+2].sum(); 
                    if a>0: best=max(best,s[i-2:i+2,j-2:j+2].sum()/a)
            out.append(best)
    return min(out),max(out)
for W in (.002,.01,.1,.3,.5):
    res=[search(W,p) for p in (0,.2,.4,.7854,1.0,1.3)]
    lo=min(a for a,b in res);hi=max(b for a,b in res)
    print("W/w %.3f  J/J0 %.4f..%.4f mid %.4f +-%.3f ; / (w/W)^(1/3): %.4f"%(W,lo,hi,(lo+hi)/2,(hi-lo)/(hi+lo),(lo+hi)/2*W**(1/3)))
