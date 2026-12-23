import sys,numpy as np
from bem import *
def trace(p,xc,wl,wu,y,t,k,elow,eside,eup,n,split=None):
    # conductor polygon, outside dielectric on the left => clockwise orientation
    # bottom: from right to left has left normal = down? direction (-1,0): left normal=(0,-1) yes
    x1,x2=xc-wl/2,xc+wl/2;u1,u2=xc-wu/2,xc+wu/2
    add(p,(x2,y),(x1,y),grade(wl,n),k,elow,1)
    # left side going up: direction (0,1): left normal=(-1,0) outside
    def side(a,b,rev):
        a=np.array(a,float);b=np.array(b,float)
        if split is None: add(p,a,b,grade(np.linalg.norm(b-a),n),k,eside,1)
        else:
            f=(split[0])/t
            m=a+(b-a)*(f if not rev else 1-f)
            e1,e2=(split[1],split[2]) if not rev else (split[2],split[1])
            add(p,a,m,grade(np.linalg.norm(m-a),n),k,e1,1);add(p,m,b,grade(np.linalg.norm(b-m),n),k,e2,1)
    side((x1,y),(u1,y+t),False)
    add(p,(u1,y+t),(u2,y+t),grade(wu,n),k,eup,1)
    side((u2,y+t),(x2,y),True)
def hline(p,x1,x2,y,eabove,ebelow,n,far=None):
    # direction +x: left normal up
    if abs(eabove-ebelow)<1e-12: return
    if far=='r': add(p,(x1,y),(x2,y),grade(x2-x1,n,False,first=1e-6),-1,eabove,ebelow)
    elif far=='l':
        g=grade(x2-x1,n,False,first=1e-6); add(p,(x1,y),(x2,y),(x2-x1)-g[::-1],-1,eabove,ebelow)
    else: add(p,(x1,y),(x2,y),grade(x2-x1,n),-1,eabove,ebelow)
def vline(p,x,y1,y2,eleft,eright,n):
    if abs(eleft-eright)<1e-12: return
    add(p,(x,y1),(x,y2),grade(y2-y1,n),-1,eleft,eright)
def ms(wl,wu,t,h,er,n=40,air=False,gap=None,mode=1,far=None):
    p=P(); e=1.0 if air else er
    F=far or 300*(h+wl)
    if gap is None:
        trace(p,0,wl,wu,h,t,0,e,1,1,n)
        hline(p,wl/2,F,h,1,e,2*n,'r');hline(p,-F,-wl/2,h,1,e,2*n,'l')
        Q=solve(p,{0:1.0}); return Q[0]
    w=max(wl,wu);c=gap/2+w/2
    trace(p,c,wl,wu,h,t,0,e,1,1,n);trace(p,-c,wl,wu,h,t,1,e,1,1,n)
    hline(p,c+wl/2,F,h,1,e,2*n,'r');hline(p,-F,-c-wl/2,h,1,e,2*n,'l');hline(p,-c+wl/2,c-wl/2,h,1,e,2*n)
    Q=solve(p,{0:1.0,1:float(mode)}); return Q[0]
def Z(c,a): return E0Z/np.sqrt(c*a)
def strip(wl,wu,t,h1,h2,e1,e2,es,n=40,air=False,gap=None,mode=1):
    p=P(); b=h1+t+h2
    if air: e1=e2=es=1.0
    F=8*b
    cs=[(0,0)] if gap is None else [(gap/2+max(wl,wu)/2,0),(-gap/2-max(wl,wu)/2,1)]
    for c,k in cs: trace(p,c,wl,wu,h1,t,k,e1,es,e2,n)
    def line(y,w,ea,eb):
        xs=sorted([(c-w/2,c+w/2) for c,k in cs])
        hline(p,-F,xs[0][0],y,ea,eb,2*n,'l');hline(p,xs[-1][1],F,y,ea,eb,2*n,'r')
        if len(xs)==2: hline(p,xs[0][1],xs[1][0],y,ea,eb,2*n)
    line(h1,wl,es,e1);line(h1+t,wu,e2,es)
    V={0:1.0}
    if gap is not None: V[1]=float(mode)
    return solve(p,V,b)[0]
def coated(wl,wu,t,h,er,c1,c2,ec,n=30,air=False):
    # coat: c1 on laminate (c1<t), c2 on trace top and sides
    p=P()
    if air: er=ec=1.0
    F=300*(h+wl)
    trace(p,0,wl,wu,h,t,0,er,ec,ec,n)
    for s in (1,-1):
        # laminate/coat interface
        if s==1: hline(p,wl/2,F,h,ec,er,2*n,'r')
        else: hline(p,-F,-wl/2,h,ec,er,2*n,'l')
        # coat step at sheared line: x at lower wl/2+c2, upper wu/2+c2
        f=c1/t; xa=wl/2+c2+(wu-wl)/2*f; xb=wu/2+c2
        if s==1: hline(p,xa,F,h+c1,1,ec,2*n,'r'); add(p,(xb,h+t),(xa,h+c1),grade(np.hypot(xb-xa,t-c1),n),-1,1,ec) if ec!=1 else None
        else: hline(p,-F,-xa,h+c1,1,ec,2*n,'l'); add(p,(-xa,h+c1),(-xb,h+t),grade(np.hypot(xb-xa,t-c1),n),-1,1,ec) if ec!=1 else None
        if ec!=1:
            if s==1: add(p,(xb,h+t+c2),(xb,h+t),grade(c2,n),-1,1,ec)
            else: add(p,(-xb,h+t),(-xb,h+t+c2),grade(c2,n),-1,1,ec)
    hline(p,-wu/2-c2,wu/2+c2,h+t+c2,1,ec,2*n)
    return solve(p,{0:1.0})[0]
if __name__=="__main__":
    for n in (24,40,60):
        print("n",n)
        c,a=ms(390,390,35,200,4.3,n),ms(390,390,35,200,4.3,n,True);print(" microstrip",c,a,Z(c,a))
        c,a=ms(390,360,35,200,4.3,n),ms(390,360,35,200,4.3,n,True);print(" trapezoid",c,a,Z(c,a))
        if n<60: c,a=coated(390,360,35,200,4.3,30,15,3.8,n),coated(390,360,35,200,4.3,30,15,3.8,n,True);print(" coated",c,a,Z(c,a))
        for m,nm in((-1,'odd'),(1,'even')):
            c,a=ms(200,200,35,150,4.3,n,False,150,m),ms(200,200,35,150,4.3,n,True,150,m);print(" pair",nm,c,a,Z(c,a))
        for m,nm in((-1,'odd'),(1,'even')):
            c,a=strip(120,110,17,200,400,4.5,4.2,4.0,n,False,150,m),strip(120,110,17,200,400,4.5,4.2,4.0,n,True,150,m);print(" inner",nm,c,a,Z(c,a))
        a=strip(1000,1000,1,499.5,499.5,1,1,1,n,True);print(" strip",a,E0Z/a)
