# Independent check: boundary element method with total charge on conductors and
# dielectric interfaces. Lengths in um. plane at y=0, optional plane at y=b.
import numpy as np
E0Z=376.730313668
gx,gw=np.polynomial.legendre.leggauss(12)
class P:  # panels
    def __init__(s): s.a=[];s.b=[];s.kind=[];s.ein=[];s.eout=[]  # kind>=0 conductor id ; -1 interface; normal = rot(b-a)=( dy,-dx)
def grade(L,n,both=True,q=None,first=1e-4):
    # graded parameter 0..1 toward 0 and 1
    if both:
        m=n//2; t=grade(1,m,False,first=first); return np.concatenate([t/2,1-t[::-1][1:]/2])*L
    r=np.linspace(0,1,n+1); k=np.log(1/first); return np.concatenate([[0],np.exp(k*(r[1:]-1))])*L
def add(p,a,b,pts,kind,eleft,eright):
    a=np.array(a,float);b=np.array(b,float);L=np.linalg.norm(b-a);d=(b-a)/L
    for i in range(len(pts)-1):
        p.a.append(a+d*pts[i]);p.b.append(a+d*pts[i+1]);p.kind.append(kind);p.ein.append(eleft);p.eout.append(eright)
def matrices(p,b=None):
    A=np.array(p.a);B=np.array(p.b);M=(A+B)/2;d=B-A;L=np.linalg.norm(d,axis=1);t=d/L[:,None]
    nrm=np.stack([-t[:,1],t[:,0]],1) # left normal
    X=M[:,None,:]
    def direct(A_,B_,t_,L_):
        r=X-A_[None]; u=(r*t_[None]).sum(-1); n_=np.stack([-t_[:,1],t_[:,0]],1); v=(r*n_[None]).sum(-1)
        u2=u-L_[None]
        r1=u*u+v*v; r2=u2*u2+v*v
        with np.errstate(divide='ignore',invalid='ignore'):
            I=0.5*(u*np.log(r1)-u2*np.log(r2))-L_[None]
            th=np.arctan2(L_[None]*v, r1-u*L_[None])
        I=I+v*th*1.0
        # grad of int ln r : along t: 0.5 ln(r1/r2); along n: angle
        gt=0.5*np.log(r1/r2)
        an=np.where(np.abs(v)<1e-9*L_[None],0.0,np.arctan2(L_[None]*v, r1-u*L_[None]))
        g=gt[...,None]*t_[None]+an[...,None]*n_[None]
        return I,g
    # potential G=-1/(2pi) ln r   (eps0=1); field E=-grad
    I,g=direct(A,B,t,L)
    # fix th: use an consistent
    if b is None:
        fl=np.array([1,-1.0]); A2=A*fl;B2=B*fl;
        t2=(B2-A2)/L[:,None]; I2,g2=direct(A2,B2,t2,L)
        G=-(I-I2)/(2*np.pi); E=(g-g2)/(2*np.pi)
    else:
        G=-I/(2*np.pi);E=g/(2*np.pi)
        for k in range(len(gx)):
            s=0.5*(gx[k]+1); w=0.5*gw[k]*L
            Q=A+(B-A)*s
            dx=X[...,0]-Q[None,:,0]; ym=X[...,1]-Q[None,:,1]; yp=X[...,1]+Q[None,:,1]
            c=np.pi/b
            D1=np.cosh(c*dx)-np.cos(c*yp); D2=np.cosh(c*dx)-np.cos(c*ym)
            r2=dx*dx+ym*ym
            near=c*c*r2<1e-6
            r2s=np.where(r2==0,1,r2)
            # ln(D2/r2) smooth
            z=np.where(near, np.log(c*c/2)+ (c*c*(dx*dx-ym*ym))/12, np.log(np.where(near,1,D2)/r2s))
            G+=w[None]*(np.log(D1)-z)/(4*np.pi)
            # E=-grad G
            g1x=c*np.sinh(c*dx)/D1; g1y=c*np.sin(c*yp)/D1
            D2s=np.where(near,1,D2)
            zx=np.where(near,c*c*dx/6, c*np.sinh(c*dx)/D2s-2*dx/r2s)
            zy=np.where(near,-c*c*ym/6, c*np.sin(c*ym)/D2s-2*ym/r2s)
            E[...,0]-=w[None]*(g1x-zx)/(4*np.pi); E[...,1]-=w[None]*(g1y-zy)/(4*np.pi)
    return G,E,L,nrm
def solve(p,V,b=None):
    G,E,L,n=matrices(p,b)
    kind=np.array(p.kind);el=np.array(p.ein);er=np.array(p.eout)
    N=len(kind);M=np.zeros((N,N));rhs=np.zeros(N)
    c=kind>=0
    M[c]=G[c]; rhs[c]=np.array([V[k] for k in kind[c]])
    i=~c
    En=(E*n[:,None,:]).sum(-1)
    M[i]=(el-er)[i][:,None]*En[i]
    M[i,i]=0
    idx=np.where(i)[0]
    M[idx,idx]+= (el+er)[i]/2   # E_n left side = Epv + s/2 (normal left)
    for q in idx: pass
    s=np.linalg.solve(M,rhs)
    Q={}
    for k in set(kind[c]):
        m=kind==k; Q[k]=(s[m]*el[m]*L[m]).sum()   # left side is outside dielectric
    return Q
