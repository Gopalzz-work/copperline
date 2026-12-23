# Two resistive planes at y=0..-t and y=B..B+t, filament at height h above the lower: exact 2-D diffusion share of the lower plane.
import numpy as np
from scipy.integrate import trapezoid
rho=1.72e-8; mu=4e-7*np.pi
def share(h,B,t,f):
    w=2*np.pi*f; d=np.sqrt(rho/(np.pi*f*mu))
    out=[]
    for k in (1e-4/B,1e-5/B):  # total current = limit k->0 of the transform
        g=np.sqrt(k*k+2j/d**2); c=np.cosh(g*t); s=np.sinh(g*t)
        # each slab: outside free space decaying: admittance-like y=(dA/dn outward)/A at the inner face
        At=c+k/g*s; dAt=g*s+k*c; y=dAt/At     # A' = y A at y=0 (rising into slab decays): dA/dy=+y*A at the top face of the lower plane
        # field between: A= a cosh k z + b sinh k z below source; a=1 -> b=y/k
        lo=lambda z:np.cosh(k*z)+y/k*np.sinh(k*z); dlo=lambda z:k*np.sinh(k*z)+y*np.cosh(k*z)
        H=B-h; A1=1/( dlo(h)/lo(h)+dlo(H)/lo(H) ) # unit current source jump in derivative
        A0=A1/lo(h); Ab=A0/At
        # current in the slab = derivative at top - derivative at bottom (k*Ab)
        Atop=A0; out.append(y*Atop-k*Ab)
    return out[-1]
for h,h2,t,f in ((100e-6,300e-6,35e-6,1e9),(100e-6,300e-6,35e-6,1e7),(100e-6,300e-6,35e-6,3e6),(100e-6,100e-6,35e-6,3e6),(200e-6,400e-6,35e-6,3e6)):
    d=np.sqrt(rho/(np.pi*f*mu)); sp=d*max(d/t,1); x=share(h,h+h2,t,f); print(h,h2,f,"spread/h %.3f"%(sp/h),"share |%.4f| re %.4f"%(abs(x),x.real),"ideal %.4f low %.4f high %.4f"%(h2/(h+h2),h2/(h+h2+sp),(h2+sp)/(h+h2+sp)))
