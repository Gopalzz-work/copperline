from via import *
T,ba,pa,an,er=1.0,.5,1.0,2.5,2.0
pl=list(np.linspace(0.08,T-0.08,6)); co=2*np.pi*8.854e-3*er*T/np.log(an/pa); 
for h in (0.02,0.01): print(cap(T,ba,pa,an,er,pl,[0,T]+pl,h=h,A=1.5,R=6.0),co)
