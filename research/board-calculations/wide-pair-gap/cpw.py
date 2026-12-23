import sys; sys.path.insert(0,'.')
from sda import *
import warnings; warnings.filterwarnings('ignore')
class Cpw:
    def __init__(S,w,s,h,e,v,layers=None,nx=4,nz=3,amax=50,up=25):
        S.w,S.s=w,s; S.lay=layers or [(e,h)]; H=sum(t for _,t in S.lay); S.nx,S.nz=nx,nz
        xc=w/2+s/2; S.Lv=w/2+s+v*H; S.Lu=up*(w/2+s+H); am=amax*2/min(s,w)
        def tr(L):
            al=(np.arange(1,int(am*L/np.pi)+2)-.5)*np.pi/L; a=al*s/2; ph=np.exp(1j*al*xc)
            X=np.array([(2/L)*np.imag(ph*1j**k*jv(k,a)) for k in range(nx)]); Z=np.array([(2/L)*np.real(ph*1j**k*(k+1)*jv(k+1,a)/a) for k in range(nz)])
            return al,X,Z,L
        S.low=tr(S.Lv); S.up=tr(S.Lu)
    def B(S,al,k0,be,low):
        kr=al**2+be**2; om=k0*c0
        if not low:
            g=np.sqrt(kr-k0**2); return kr,om*e0/g,-g/(om*mu0)
        # from the plane up: layers listed trace->plane
        Be=Bh=None
        for e,h in S.lay[::-1]:
            k2=e*k0**2-kr; k=np.sqrt(np.abs(k2)); x=np.minimum(k*h,300)
            t=np.where(k2>=0,np.tan(x),np.tanh(x))
            # characteristic: Ye=om e0 e/ky ; Yh=ky/(om mu). shorted: Y=-jYc cot. general transform on B with sign
            if Be is None:
                q=k/t; Be=-om*e0*e*q/k2; Bh=-q/(om*mu0)
            else:
                sg=np.where(k2>=0,1.,-1.)
                # Y'=Yc (Y + jYc tan)/(Yc + jY tan), Y=jB
                # TE: Yc=ky/(om mu); real form
                def tf(Bv,yc2,ycT,Toy): return (Bv+ycT)/(1-Bv*Toy)
                ce=om*e0*e; Be=tf(Be,None,ce*t/k,k*t*sg/ce)
                ch=1/(om*mu0); Bh=tf(Bh,None,ch*k*t*sg,t/(ch*k))
        return kr,Be,Bh
    def G(S,k0,n):
        be=n*k0; o=0
        for (al,X,Z,L),low in((S.low,True),(S.up,False)):
            kr,Be,Bh=S.B(al,k0,be,low); A=(be**2*Be+al**2*Bh)/kr; C=(al**2*Be+be**2*Bh)/kr; D=-al*be*(Be-Bh)/kr
            xz=L*(X*D)@Z.T; o=o+np.block([[L*(X*C)@X.T,xz],[xz.T,L*(Z*A)@Z.T]])
        return o
    def red(S,k0,n):
        G=S.G(k0,n); return G[0,0]-G[0,1:]@np.linalg.solve(G[1:,1:],G[1:,0])
    def cur(S,k0,n):
        G=S.G(k0,n); c=np.r_[1,-np.linalg.solve(G[1:,1:],G[1:,0])]; be=n*k0; I=0
        for (al,X,Z,L),low in((S.low,True),(S.up,False)):
            kr,Be,Bh=S.B(al,k0,be,low); A=(be**2*Be+al**2*Bh)/kr; D=-al*be*(Be-Bh)/kr
            I+=2*np.sum((A*(c[S.nx:]@Z)+D*(c[:S.nx]@X))*np.sin(al*(S.w+S.s)/2)/al*jv(0,al*S.s/2))
        return I
    def mode(S,k0,guess,span=.03):
        f=lambda n:S.red(k0,n); ns=np.linspace(max(1.0005,guess*(1-span)),guess*(1+span),41); v=[f(n) for n in ns]; r=[]
        for i in range(40):
            if v[i]*v[i+1]<0:
                x=brentq(f,ns[i],ns[i+1],xtol=1e-11)
                if abs(f(x))<1e-3*max(abs(v[i]),abs(v[i+1])):
                    d=1e-6; F=abs(f(x+d)-f(x-d))/(2*d*k0); I=abs(S.cur(k0,x)); r.append((x,F/2/I**2, F/2/I))  # Z_PI=2P/I^2,4P=F ; 2P/(V I)
        return r
if __name__=='__main__':
    # check: 0.35 mm strip, gap .2, h .2, 4.3 ; via 3 h
    for v in (1,3,6):
        c=Cpw(.35,.2,.2,4.3,v); c=Cpw(.35e-3,.2e-3,.2e-3,4.3,v); sz=.75e-3; g=1.75; o=[]
        for z in (.004,.02,.04,.06,.08,.1):
            k0=2*np.pi*z/sz/np.sqrt(4.3); m=c.mode(k0,g,.25 if not o else .03); 
            if not m: o.append(None); continue
            x=min(m,key=lambda q:abs(q[0]-g)); g=x[0]; o.append((z,round(x[0],4),round(x[1],3),round(x[2],4),len(m)))
        print(v,o)
