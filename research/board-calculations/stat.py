# Independent static finite-volume check: outer pair, rectangular copper, conformal mask, open or full gap
from fw import graded
import numpy as np, scipy.sparse as sp, scipy.sparse.linalg as sl
def cap(w,t,h,gap,er,c,em,mode,full,air,fine,grow,box=40):
    x0=gap/2; xr=x0+w; W=w+h
    px=[(0,0)]+([(x0-c,0)] if not full and x0>c else [])+[(x0,1),(xr,1),(xr+c,0),(xr+box*W,0)]
    py=[(0,0),(h,1),(h+min(c,t*.999),0),(h+t,1),(h+t+c,0),(h+box*W,0)]
    x=graded(px,fine,grow,W*3); y=graded(py,fine,grow,W*3)
    nx,ny=len(x),len(y); dx,dy=np.diff(x),np.diff(y); XC,YC=np.meshgrid((x[1:]+x[:-1])/2,(y[1:]+y[:-1])/2,indexing='ij')
    e=np.ones_like(XC)
    if not air:
        e[YC<h]=er; near=(XC<xr+c)&((XC>x0-c)|full)
        e[(YC>h)&((YC<h+c)|(near&(YC<h+t+c)))]=em
    met=(XC>x0)&(XC<xr)&(YC>h)&(YC<h+t); e[met]=1
    idx=np.arange(nx*ny).reshape(nx,ny)
    cx=np.zeros((nx-1,ny)); cx[:,:-1]+=e*dy/2; cx[:,1:]+=e*dy/2; cx=cx/dx[:,None]
    cy=np.zeros((nx,ny-1)); cy[:-1]+=e*dx[:,None]/2; cy[1:]+=e*dx[:,None]/2; cy=cy/dy
    r=np.concatenate([idx[:-1].ravel(),idx[:,:-1].ravel()]); q=np.concatenate([idx[1:].ravel(),idx[:,1:].ravel()]); v=np.concatenate([cx.ravel(),cy.ravel()])
    N=nx*ny; O=sp.coo_matrix((v,(r,q)),shape=(N,N)); O=O+O.T; K=(sp.diags(np.asarray(O.sum(1)).ravel())-O).tocsr()
    X,Y=np.meshgrid(x,y,indexing='ij'); eps=1e-12
    tr=(X>=x0-eps)&(X<=xr+eps)&(Y>=h-eps)&(Y<=h+t+eps); z=np.zeros_like(tr); z[-1]=z[:,0]=z[:,-1]=True
    if mode=='odd': z[0]=True
    fr=np.flatnonzero(~(tr|z).ravel()); u=tr.ravel().astype(float); u[fr]=sl.splu(K[fr][:,fr].tocsc()).solve(-(K@u)[fr]); return u@(K@u)
def Z(mode,full,fine,grow,**k):
    a=cap(mode=mode,full=full,air=True,fine=fine,grow=grow,**k); b=cap(mode=mode,full=full,air=False,fine=fine,grow=grow,**k)
    return 376.730313668/np.sqrt(a*b)*(2 if mode=='odd' else .5)
u=1e-6
for name,k in (("w200 t35 h150 g150 er4.3 mask 25/3.8",dict(w=200*u,t=35*u,h=150*u,gap=150*u,er=4.3,c=25*u,em=3.8)),("w100 t35 h100 g100 er4.2 mask 25/3.8",dict(w=100*u,t=35*u,h=100*u,gap=100*u,er=4.2,c=25*u,em=3.8)),("w200 t35 h200 g150 er4.3 mask 40/8",dict(w=200*u,t=35*u,h=200*u,gap=150*u,er=4.3,c=40*u,em=8.0))):
    for full in (False,True):
        print(name,"full" if full else "open",["%.3f"%Z(m,full,f,g,**k) for m in ('odd','even') for f,g in ((.6e-6,.12),(.3e-6,.08))],flush=True)
