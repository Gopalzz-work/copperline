from via import *
from concurrent.futures import ProcessPoolExecutor
def run(c):
    T,ba,pa,an,er,A,R,h=c; co=2*np.pi*8.854e-3*er*T/np.log(an/pa); n=max(2,int(T/0.16)); pl=list(np.linspace(0.08,T-0.08,n))
    return c,round(cap(T,ba,pa,an,er,pl,[0,T]+pl,h=h,A=A,R=R)/co,3)
cs=[(3.0,2.5,3.0,7.4,2.0,1.5,8.0,.04),(3.0,2.5,3.0,7.4,2.0,6.0,12.0,.04),(3.0,2.5,3.0,7.4,2.0,10.0,20.0,.05),(1.0,.8,1.0,2.5,2.0,1.5,8.0,.02),(1.0,.8,1.0,2.5,2.0,4.0,8.0,.02)]
with ProcessPoolExecutor(4) as ex:
    for r in ex.map(run,cs): print(r)
T,ba,pa,an,er=3.2,.2,.65,.91,20
for h in (.04,.02): print("low",cap(T,ba,pa,an,er,[T-.12],[0,T],h=h,A=3,R=6.0),jg(T,pa,an,er))
