# Axisymmetric static capacitance of a via through planes, finite volumes. Lengths in mm.
import numpy as np, scipy.sparse as sp, scipy.sparse.linalg as la
def cap(T,barrel,pad,anti,er,planes,pads,h=0.02,cu=0.035,R=5.0,A=2.0):
    # planes: z of plane centres; pads: z of pad centres (outer pads at 0 and T)
    nr=int(round(R/h)); nz=int(round((T+2*A)/h)); z0=-A
    r=(np.arange(nr)+0.5)*h; z=z0+(np.arange(nz)+0.5)*h
    RR,ZZ=np.meshgrid(r,z,indexing='ij')
    eps=np.where((ZZ>0)&(ZZ<T),er,1.0)
    V=np.full(RR.shape,np.nan)
    th=max(cu,h)/2
    V[(RR<barrel/2)&(ZZ>-th)&(ZZ<T+th)]=1
    for p in pads: V[(RR<pad/2)&(abs(ZZ-p)<=th*1.001)]=1
    for p in planes: V[(RR>anti/2)&(abs(ZZ-p)<=th*1.001)]=0
    V[-1,:]=0;V[:,0]=0;V[:,-1]=0
    idx=-np.ones(V.shape,int); free=np.isnan(V); idx[free]=np.arange(free.sum())
    # conductance between cells
    def harm(a,b): return 2*a*b/(a+b)
    gr=harm(eps[:-1,:],eps[1:,:])*(2*np.pi*(np.arange(1,nr)*h))[:,None]  # area 2 pi r h / h
    gz=harm(eps[:,:-1],eps[:,1:])*(2*np.pi*r*h/h)[:,None]
    I=[];J=[];D=[];b=np.zeros(free.sum())
    def add(a,bb,g):
        fa=free[a];fb=free[bb]
        ia=idx[a];ib=idx[bb]
        m=fa; I.append(ia[m]);J.append(ia[m]);D.append(g[m])
        m=fb; I.append(ib[m]);J.append(ib[m]);D.append(g[m])
        m=fa&fb; I.append(ia[m]);J.append(ib[m]);D.append(-g[m]);I.append(ib[m]);J.append(ia[m]);D.append(-g[m])
        m=fa&~fb; np.add.at(b,ia[m],g[m]*V[bb][m]); m=fb&~fa; np.add.at(b,ib[m],g[m]*V[a][m])
    s=slice
    add((s(None,-1),s(None)),(s(1,None),s(None)),gr); add((s(None),s(None,-1)),(s(None),s(1,None)),gz)
    M=sp.csr_matrix((np.concatenate(D),(np.concatenate(I),np.concatenate(J))),shape=(free.sum(),)*2)
    x=la.spsolve(M.tocsc(),b); U=V.copy();U[free]=x
    E=(gr*(U[1:,:]-U[:-1,:])**2).sum()+(gz*(U[:,1:]-U[:,:-1])**2).sum()
    return E*8.854e-15*1e12  # pF (mm)
def jg(T,pad,anti,er): return 2*np.pi*8.854e-15*er*T*pad/(anti-pad)*1e12
if __name__=='__main__':
    for name,T,ba,pa,an,er in (("spec",1.6,.41,.71,1.27,4.7),("small",1.6,.3,.5,.7,4.3),("fine",1.0,.2,.4,.6,4.0),("wide",1.6,.3,.6,1.2,4.3)):
        v=jg(T,pa,an,er); co=2*np.pi*8.854e-3*er*T/np.log(an/pa)
        out=[]
        for np_ in (1,2,4,6):
            if np_==1: pl=[T-0.2]
            elif np_==2: pl=[0.2,T-0.2]
            else: pl=list(np.linspace(0.1,T-0.1,np_))
            a=cap(T,ba,pa,an,er,pl,[0,T]); b=cap(T,ba,pa,an,er,pl,[0,T]+pl)
            out.append("%d planes %.3f/%.3f"%(np_,a,b))
        print(name,"J&G %.3f coax %.3f |"%(v,co),"; ".join(out))
