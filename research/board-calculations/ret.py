# Return current under a filament at height h over a copper plane of thickness t. Exact 2-D diffusion.
import numpy as np
rho=1.72e-8; mu=4e-7*np.pi
k=np.concatenate([np.linspace(1e-6,1,20001),np.linspace(1,60,60000)[1:]])  # k h
def shares(h,t,f,X):
    w=2*np.pi*f; d=np.sqrt(rho/(np.pi*f*mu)); g2=2j/d**2
    kk=k/h; g=np.sqrt(kk**2+g2)
    # vector potential A: above plane source; slab 0..-t; below free space.  Total sheet current / (-I)
    # slab solution a*cosh+b*sinh; interface: A continuous, dA/dz continuous (mu=mu0)
    # reflection: J_total(k) = I e^{-kh} * [1 - (stuff)] -> plane current = (H_above - H_below)
    c=np.cosh(np.clip(g*t,None,300)); s=np.sinh(g*t)
    # A top =1 -> bottom: A(-z)= c' ... let bottom A=1, dA/dz=k at z=-t  => A(0)=c+k/g s ; A'(0)=g s + k c
    At=c+kk/g*s; dAt=g*s+kk*c
    R=(kk*At-dAt)/(kk*At+dAt)       # incident e^{kz}, reflected R e^{-kz}
    T=(1+R)/At                       # A at bottom for unit incident
    H=(1-R)-T                        # (dA/dz above - below)/k
    J=np.exp(-k)*H/2                 # normalised so that perfect plane gives e^{-kh}
    return [2/np.pi*np.trapezoid(J*np.sin(k*x)/k,k) for x in X]
X=[0.5,1,3,10]
for h,t,f in ((200e-6,35e-6,1e9),(200e-6,35e-6,1e7),(200e-6,35e-6,3e6),(200e-6,35e-6,1e6),(100e-6,17e-6,1e7),(100e-6,17e-6,3e7),(1500e-6,35e-6,1e5),(1500e-6,35e-6,3e5),(75e-6,70e-6,3e6),(75e-6,15e-6,1e8)):
    d=np.sqrt(rho/(np.pi*f*mu)); shift=d*max(d/t,1)
    sh=shares(h,t,f,X)
    print("h %g t %g f %g shift/h %.3f"%(h*1e6,t*1e6,f,shift/h)," ".join("x=%g ideal %.3f low %.3f |s| %.3f re %.3f;"%(x,2/np.pi*np.arctan(x),2/np.pi*np.arctan(x/(1+shift/h)),abs(s),s.real) for x,s in zip(X,sh)))
