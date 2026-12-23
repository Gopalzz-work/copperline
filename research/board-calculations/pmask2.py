# outer pair with mask and an open gap between the masks
from pmask import *
def pairo(w,t,h,g,er,c1,c2,ec,mode,n=24,air=False):
    p=P()
    if air: er=ec=1.0
    c=g/2+w/2; F=300*(h+w); e=c+w/2; i=g/2
    trace(p,c,w,w,h,t,0,er,ec,ec,n); trace(p,-c,w,w,h,t,1,er,ec,ec,n)
    hline(p,-i,i,h,ec,er,2*n); hline(p,e,F,h,ec,er,2*n,'r'); hline(p,-F,-e,h,ec,er,2*n,'l')
    hline(p,e+c2,F,h+c1,1,ec,2*n,'r'); hline(p,-F,-e-c2,h+c1,1,ec,2*n,'l'); hline(p,-i+c2,i-c2,h+c1,1,ec,n)
    if ec!=1:
        y1,y2=h+c1,h+t+c2; q=grade(y2-y1,n)
        add(p,(e+c2,y2),(e+c2,y1),q,-1,1,ec); add(p,(-e-c2,y1),(-e-c2,y2),q,-1,1,ec)
        add(p,(i-c2,y1),(i-c2,y2),q,-1,1,ec); add(p,(-i+c2,y2),(-i+c2,y1),q,-1,1,ec)
    for s in (1,-1):
        xs=[i-c2,i,e,e+c2]
        for u,v in zip(xs,xs[1:]): u,v=sorted((s*u,s*v)); hline(p,u,v,h+t+c2,1,ec,n)
    return solve(p,{0:1.0,1:float(mode)})[0]
for A in ((200,35,200,150,4.3,20,40,8.0),(200,35,200,150,4.3,34.99,40,8.0)):
  for n in (16,24):
    print(A,n,[Z(pairo(*A,m,n=n),pairo(*A,m,n=n,air=True))*(2 if m<0 else .5) for m in (-1,1)])
