# Independent finite differences: wide copper, neck, wide copper, neck, wide copper in a row.
# Highest window mean integral J^2 / integral J on a grid of quarter windows, in units of I/(neck width * thickness).
import numpy as np, sys
def solve(mask,left,right):
    ny,nx=mask.shape; gx=np.zeros((ny,nx+1)); gy=np.zeros((ny+1,nx))
    gx[:,1:-1]=mask[:,1:]&mask[:,:-1]; gy[1:-1,:]=mask[1:,:]&mask[:-1,:]
    gl=np.zeros((ny,nx)); gl[:,0]=2.*mask[:,0]; gr=np.zeros((ny,nx)); gr[:,-1]=2.*mask[:,-1]
    D=gx[:,1:]+gx[:,:-1]+gy[1:,:]+gy[:-1,:]+gl+gr; D[D==0]=1
    def A(v):
        fx=np.zeros((ny,nx+1)); fx[:,1:-1]=gx[:,1:-1]*(v[:,1:]-v[:,:-1]); fy=np.zeros((ny+1,nx)); fy[1:-1,:]=gy[1:-1,:]*(v[1:,:]-v[:-1,:])
        return -(fx[:,1:]-fx[:,:-1])-(fy[1:,:]-fy[:-1,:])+(gl+gr)*v
    b=gl*1.0; v=mask*np.linspace(1,0,nx)[None,:]; r=(b-A(v))*mask; z=r/D; p=z.copy(); rz=(r*z).sum(); r0=np.sqrt((b*b).sum())
    for k in range(20000):
        Ap=A(p); a=rz/(p*Ap).sum(); v+=a*p; r-=a*Ap
        if np.sqrt((r*r).sum())<1e-9*r0: break
        z=r/D; n=(r*z).sum(); p=z+n/rz*p; rz=n
    fx=np.zeros((ny,nx+1)); fx[:,1:-1]=gx[:,1:-1]*(v[:,:-1]-v[:,1:]); fx[:,0]=gl[:,0]*(1-v[:,0]); fx[:,-1]=gr[:,-1]*v[:,-1]
    fy=np.zeros((ny+1,nx)); fy[1:-1,:]=gy[1:-1,:]*(v[:-1,:]-v[1:,:])
    return fx,fy,k
def run(h,width,length,gap,W,half=.6,out=.5):
    n=lambda a:int(round(a/h)); xs=[out,length,gap,length,out] if gap>0 else [out,length,out]
    mask=np.zeros((2*n(half),sum(map(n,xs))),bool); x=0
    for i,s in enumerate(xs):
        if i%2==0: mask[:,x:x+n(s)]=True
        else: mask[n(half)-n(width/2):n(half)+n(width/2),x:x+n(s)]=True
        x+=n(s)
    fx,fy,k=solve(mask,0,0); I=fx[:,0].sum()
    J2=.5*(fx[:,1:]**2+fx[:,:-1]**2)+.5*(fy[1:]**2+fy[:-1]**2); J2c=(.5*(fx[:,1:]+fx[:,:-1]))**2+(.5*(fy[1:]+fy[:-1]))**2
    J=np.sqrt(J2c); Jn=I/n(width)
    q=n(W/4); res=[]
    c1=np.cumsum(np.cumsum(np.pad(J,((1,0),(1,0))),0),1); c2=np.cumsum(np.cumsum(np.pad(J2,((1,0),(1,0))),0),1)
    box=lambda c,y,x,a,b:c[min(y+a,c.shape[0]-1),min(x+b,c.shape[1]-1)]-c[max(y,0),min(x+b,c.shape[1]-1)]-c[min(y+a,c.shape[0]-1),max(x,0)]+c[max(y,0),max(x,0)]
    ny,nx=J.shape; st=max(q//4,1)
    for u in range(0,q,st):
        for w in range(0,q,st):
            best=0
            for y in range(w,ny-4*q+1,q):
                for x in range(u,nx-4*q+1,q):
                    if box(c1,y+q,x+q,2*q,2*q)<=0: continue
                    # middle at copper: one of the 4 middle parts
                    a=box(c1,y,x,4*q,4*q); best=max(best,box(c2,y,x,4*q,4*q)/a if a>0 else 0)
            res.append(best/Jn)
    return min(res),max(res),k
W=.5
for name,(wd,ln,gp) in {"two necks .05x.05 gap .25":(.05,.05,.25),"two necks .025x.05 gap .25":(.025,.05,.25),"one neck .1x.25":(.1,.25,0),"one neck .1x.5":(.1,.5,0),"one .1x.625":(.1,.625,0),"one .5x.625":(.5,.625,0)}.items():
    for h in (.0125/2,.0125/4):
        lo,hi,k=run(h,wd,ln,gp,W); print("%-28s h %.5f  %.4f..%.4f mid %.4f (%d steps)"%(name,h,lo,hi,(lo+hi)/2,k),flush=True)
