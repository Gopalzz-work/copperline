# Independent full-wave 2-D mode solver (Ex,Ey on a Yee grid). Half cross section, symmetry x=0.
import numpy as np, scipy.sparse as sp, scipy.sparse.linalg as sl
c0=299792458.0; mu0=4e-7*np.pi; e0=1/(mu0*c0*c0); eta0=mu0*c0
def graded(pts, fine, grow, hmax):
    """lines through pts=[(pos,corner?)], spacing fine at corners."""
    out=[pts[0][0]]
    corners=np.array([p for p,c in pts if c])
    for (a,_),(b,_) in zip(pts[:-1],pts[1:]):
        # integrate density
        xs=np.linspace(a,b,4001)
        d=np.min(np.abs(xs[:,None]-corners[None,:]),axis=1)
        h=np.minimum(fine+grow*d,hmax)
        cum=np.concatenate([[0],np.cumsum(0.5*(1/h[1:]+1/h[:-1])*np.diff(xs))])
        n=max(1,int(np.ceil(cum[-1])))
        out+=list(np.interp(np.arange(1,n+1)*cum[-1]/n,cum,xs))
        out[-1]=b
    return np.array(out)
class Guide:
    def __init__(s,x,y,epsf,metalx,metaly,metaln,sym='pmc'):
        """x,y node lines. epsf(xc,yc) cell permittivity. metalx(i,j): Ex edge (i+.5,j) in metal; metaly(i,j): Ey edge (i,j+.5); metaln: node"""
        s.x,s.y=x,y; nx,ny=len(x),len(y); s.nx,s.ny=nx,ny
        dx,dy=np.diff(x),np.diff(y); s.dx,s.dy=dx,dy
        xc=(x[1:]+x[:-1])/2; yc=(y[1:]+y[:-1])/2
        eps=np.array([[epsf(a,b) for b in yc] for a in xc]) # [i,j]
        # dual lengths
        ddx=np.empty(nx); ddx[1:-1]=(dx[1:]+dx[:-1])/2; ddx[0]=dx[0]/2; ddx[-1]=dx[-1]/2
        ddy=np.empty(ny); ddy[1:-1]=(dy[1:]+dy[:-1])/2; ddy[0]=dy[0]/2; ddy[-1]=dy[-1]/2
        s.ddx,s.ddy=ddx,ddy
        # eps on Ex edges (i+.5,j): average in y ; Ey edges (i,j+.5): average in x
        ex=np.zeros((nx-1,ny)); 
        ex[:,1:-1]=(eps[:,1:]*dy[1:]+eps[:,:-1]*dy[:-1])/(dy[1:]+dy[:-1]); ex[:,0]=eps[:,0]; ex[:,-1]=eps[:,-1]
        ey=np.zeros((nx,ny-1)); 
        ey[1:-1,:]=(eps[1:,:]*dx[1:,None]+eps[:-1,:]*dx[:-1,None])/(dx[1:]+dx[:-1])[:,None]; ey[0]=eps[0]; ey[-1]=eps[-1]
        # Ex is tangential to horizontal interfaces -> average right. Ey tangential to vertical ones -> average right.
        ez=np.zeros((nx,ny)); A=np.zeros((nx,ny))
        for di in (0,1):
            for dj in (0,1):
                ez[di:nx-1+di,dj:ny-1+dj]+=eps*dx[:,None]*dy[None,:]/4
                A[di:nx-1+di,dj:ny-1+dj]+=(dx[:,None]*dy[None,:])/4
        ez/=A
        s.eps,s.ex,s.ey,s.ez=eps,ex,ey,ez
        I,J=np.meshgrid(np.arange(nx-1),np.arange(ny),indexing='ij'); mx=metalx(I,J)|(J==0)|(J==ny-1)
        I,J=np.meshgrid(np.arange(nx),np.arange(ny-1),indexing='ij'); my=metaly(I,J)|(I==nx-1)
        I,J=np.meshgrid(np.arange(nx),np.arange(ny),indexing='ij'); mn=metaln(I,J)|(J==0)|(J==ny-1)|(I==nx-1)
        if sym=='pec': my=my|(np.arange(nx)[:,None]==0); mn=mn|(np.arange(nx)[:,None]==0)
        s.mx,s.my,s.mn=mx,my,mn
        s.fx=np.flatnonzero(~mx.ravel()); s.fy=np.flatnonzero(~my.ravel())
        Ix,Iy=sp.identity(nx,format='csr'),sp.identity(ny,format='csr')
        def D(n,h): return sp.diags([-1/h,1/h],[0,1],shape=(n-1,n),format='csr')
        Dx,Dy=D(nx,dx),D(ny,dy)
        # backward (dual) differences with field zero outside / symmetric at x=0 (Ex odd => Ex(-)= -Ex(+))
        def B(n,h):
            M=sp.lil_matrix((n,n-1))
            for i in range(n):
                if i<n-1: M[i,i]=1/h[i]
                if i>0: M[i,i-1]=-1/h[i]
            return M.tocsr()
        Bx,By=B(nx,ddx),B(ny,ddy)
        # Hz-like: W = dEy/dx - dEx/dy at centres
        Cy=sp.kron(Dx,sp.identity(ny-1)); Cx=-sp.kron(sp.identity(nx-1),Dy)
        # curl back: Ex eq: dW/dy ; Ey eq: -dW/dx
        # curlcurl E = (d/dy W, -d/dx W)
        cx=sp.kron(sp.identity(nx-1),By); cy=-sp.kron(Bx,sp.identity(ny-1))
        # at x=0 (PMC): Hz tangential... W odd => handled: dW/dx at i=0 = 2W/dx ; ddx[0]=dx/2 ok
        dv=sp.hstack([sp.kron(Bx,Iy)@sp.diags(ex.ravel()),sp.kron(Ix,By)@sp.diags(ey.ravel())]).tocsr()
        inv=1/ez.ravel(); inv[mn.ravel()]=0
        gr=sp.vstack([sp.kron(Dx,Iy),sp.kron(Ix,Dy)])
        CC=sp.bmat([[cx@Cx,cx@Cy],[cy@Cx,cy@Cy]])
        GD=gr@sp.diags(inv)@dv
        keep=np.concatenate([s.fx,mx.size+s.fy])
        s.keep=keep; s.N=mx.size+my.size
        s.K=(-CC+GD).tocsr()[keep][:,keep].tocsc()
        s.E=sp.diags(np.concatenate([ex.ravel(),ey.ravel()])[keep]).tocsc()
        s.dv=sp.diags(inv)@dv
    def solve(s,f,guess,k=1):
        k0=2*np.pi*f/c0
        A=s.K+k0*k0*s.E
        w,v=sl.eigs(A,k=k,sigma=guess*k0*k0,which='LM',tol=1e-10)
        return k0,w,v
    def fields(s,k0,w,v):
        beta=np.sqrt(w.real)
        e=np.zeros(s.N); 
        vv=v/v[np.argmax(abs(v))]; e[s.keep]=vv.real
        nx,ny=s.nx,s.ny
        Ex=e[:s.mx.size].reshape(nx-1,ny); Ey=e[s.mx.size:].reshape(nx,ny-1)
        # jbeta eps Ez = div(eps Et)  -> let Ez=-j*ez' : beta*ez' = div  (e^{-j beta z})
        # div_t(eps Et) - j beta eps Ez = 0 -> Ez = div/(j beta eps) = -j div/(beta eps)
        ezp=(s.dv@e).reshape(nx,ny)/beta  # Ez = -j ezp
        # curl E = -j w mu H : Hx: dEz/dy + j beta Ey = -j w mu Hx -> -j dezp/dy + j beta Ey = -j w mu Hx
        wm=k0*eta0
        Hx=(np.diff(ezp,axis=1)/s.dy[None,:]-beta*Ey)/wm      # at Ey points (i,j+.5)
        # -j beta Ex - dEz/dx = -j w mu Hy -> Hy=(beta Ex - dezp/dx)/(wm)
        Hy=(beta*Ex-np.diff(ezp,axis=0)/s.dx[:,None])/wm      # at Ex points
        P=np.sum(Ex*Hy*s.dx[:,None]*s.ddy[None,:])-np.sum(Ey*Hx*s.ddx[:,None]*s.dy[None,:])
        return beta,Ex,Ey,Hx,Hy,P/2
    def current(s,Hx,Hy,i0,i1,j0,j1):
        """half-loop current around conductor nodes i0..i1, j0..j1 (i0=0: symmetry half => returns half current)"""
        # Ampere integral on dual cells: sum over nodes in the box of curl H - use boundary.
        # right side at x between i1 and i1+1: Hy at (i1+.5, j) j0..j1 ; top: Hx at (i, j1+.5); bottom: Hx at (i,j0-.5); left if i0>0
        I=np.sum(Hy[i1,j0:j1+1]*s.ddy[j0:j1+1])
        I-=np.sum(Hx[i0:i1+1,j1]*s.ddx[i0:i1+1])
        I+=np.sum(Hx[i0:i1+1,j0-1]*s.ddx[i0:i1+1])
        if i0>0: I-=np.sum(Hy[i0-1,j0:j1+1]*s.ddy[j0:j1+1])
        return I
