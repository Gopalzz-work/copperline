import sys,numpy as np
from bem import *
from cases import trace,hline,Z
def cg(w,t,h,g,er,c1,c2,ec,n=30,air=False,W=3000):
    p=P()
    if air: er=ec=1.0
    trace(p,0,w,w,h,t,0,er,ec,ec,n)
    a=w/2+g; b=a+W
    for s in (1,-1):
        X=lambda x:s*x
        # ground copper
        c=s*(a+b)/2
        x1,x2=c-W/2,c+W/2
        gl=grade(W,2*n)
        add(p,(x2,h),(x1,h),gl,1,er,1); add(p,(x1,h),(x1,h+t),grade(t,n),1,ec,1); add(p,(x1,h+t),(x2,h+t),gl,1,ec,1); add(p,(x2,h+t),(x2,h),grade(t,n),1,ec,1)
        def hl(u,v,y,ea,eb,m):
            u,v=sorted((s*u,s*v)); hline(p,u,v,y,ea,eb,m)
        hl(w/2,a,h,ec,er,n); hl(w/2+c2,a-c2,h+c1,1,ec,n)
        if ec!=1:
            y1,y2=h+c1,h+t+c2; L=y2-y1; pts=grade(L,n)
            # trace side step: coat toward trace, air toward gap
            def v(x,coat_right):
                # direction up: left normal = -x
                add(p,(x,y1),(x,y2),pts,-1,1.0 if coat_right else ec,ec if coat_right else 1.0)
            v(s*(w/2+c2),s<0); v(s*(a-c2),s>0)
        hl(a-c2,b,h+t+c2,1,ec,2*n)
    hline(p,-w/2-c2,w/2+c2,h+t+c2,1,ec,n)
    return solve(p,{0:1.0,1:0.0})[0]
for args in ((200,35,200,120,4.3,10,40,8.0),(200,35,200,120,4.3,10,40,4.0)):
    for n in (16,24,34):
        c,a=cg(*args,n=n),cg(*args,n=n,air=True); print(args,n,Z(c,a),c,a)
