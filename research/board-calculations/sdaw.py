from sda import *
um=1e-6
def r(w,low,up,s=0.1):
    L=Line(w*um,[(t*um,e) for t,e in low],[(t*um,e) for t,e in up],False,nb=3); size=w+2*sum(t for t,_ in low)+sum(t for t,_ in up); em=max(e for _,e in low+up)
    f=s*c0/np.sqrt(em)/(size*um); a=L.solve(2e-3*f); b=L.solve(f); return (b[1]/a[1]-1)/s**1.5,(np.sqrt(b[0]/a[0])-1)/s**1.5
for w in (200,100,50,20,10,4,1): print(w,np.round(r(w,[(300,3),(700,1)],[(400,3)]),3),np.round(r(w,[(1000,4.3)],[]),3),np.round(r(w,[(1000,2)],[]),3),np.round(r(w,[(1000,1.05)],[]),3))
