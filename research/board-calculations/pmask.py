# merged mask: pair, and trace with ground copper, rectangular copper, flat top of the mask
from bem import *
from cases import trace,hline,Z
def pair(w,t,h,g,er,c1,c2,ec,mode,n=24,air=False):
    p=P(); 
    if air: er=ec=1.0
    c=g/2+w/2; F=300*(h+w); e=c+w/2
    trace(p,c,w,w,h,t,0,er,ec,ec,n); trace(p,-c,w,w,h,t,1,er,ec,ec,n)
    hline(p,-g/2,g/2,h,ec,er,2*n)
    hline(p,e,F,h,ec,er,2*n,'r'); hline(p,-F,-e,h,ec,er,2*n,'l')
    hline(p,e+c2,F,h+c1,1,ec,2*n,'r'); hline(p,-F,-e-c2,h+c1,1,ec,2*n,'l')
    if ec!=1:
        y1,y2=h+c1,h+t+c2
        add(p,(e+c2,y2),(e+c2,y1),grade(y2-y1,n),-1,1,ec); add(p,(-e-c2,y1),(-e-c2,y2),grade(y2-y1,n),-1,1,ec)
    xs=[-e-c2,-e,-g/2,g/2,e,e+c2]
    for u,v in zip(xs,xs[1:]): hline(p,u,v,h+t+c2,1,ec,n)
    return solve(p,{0:1.0,1:float(mode)})[0]
def ground(w,t,h,g,er,c2,ec,n=24,air=False,W=3000):
    p=P()
    if air: er=ec=1.0
    trace(p,0,w,w,h,t,0,er,ec,ec,n); a=w/2+g; b=a+W
    for s in (1,-1):
        c=s*(a+b)/2; x1,x2=c-W/2,c+W/2; gl=grade(W,2*n)
        add(p,(x2,h),(x1,h),gl,1,er,1); add(p,(x1,h),(x1,h+t),grade(t,n),1,ec,1); add(p,(x1,h+t),(x2,h+t),gl,1,ec,1); add(p,(x2,h+t),(x2,h),grade(t,n),1,ec,1)
        u,v=sorted((s*w/2,s*a)); hline(p,u,v,h,ec,er,n)
    xs=[-b,-a-200,-a,-w/2,0,w/2,a,a+200,b]
    for u,v in zip(xs,xs[1:]): hline(p,u,v,h+t+c2,1,ec,n)
    return solve(p,{0:1.0,1:0.0})[0]
A=(200,35,200,60,4.3,20,40,8.0)
for n in (16,24,32): 
    for m in (-1,1): c,a=pair(*A,m,n=n),pair(*A,m,n=n,air=True); print(n,m,Z(c,a)*(2 if m<0 else .5))
for n in (16,24,32): c,a=ground(200,35,200,60,4.3,40,8.0,n=n),ground(200,35,200,60,4.3,40,8.0,n=n,air=True); print("ground",n,Z(c,a))
