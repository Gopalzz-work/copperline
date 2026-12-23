from cpwg import *
from cp2x import sz
def tr(w,g,h,er,A,f,nb=5,amax=30,N=10):
    L=C(w,g,[(h,er)],[],False,A,nb=nb,amax=amax); r0=L.solve(f/200); n=r0[0]
    for q in np.linspace(f/N,f,N): r=L.solve(q,n); n=r[0]
    s=sz(L,f); return 'size %.3f limit %.2f%% | n %+.2f%% Zpi %+.2f%% Zpv %+.2f%% Zvi %+.2f%%'%(s,100*s**1.5,100*(r[0]/r0[0]-1),100*(r[1]/r0[1]-1),100*(r[2]/r0[2]-1),100*(r[3]/r0[3]-1)),'Z0 %.2f'%r0[1]
# metres
print('conv'); 
for nb,am in ((4,20),(5,30),(6,60),(8,100)): print(nb,am,tr(.2e-3,.2e-3,.2e-3,4.3,.3e-3+2e-3,24.1e9,nb,am))
print('practical: w0.35 g0.2 h0.2 er4.3')
for d in (1e-3,2e-3,3e-3,5e-3,7e-3):
    for f in (5e9,8e9,1e10,1.5e10):
        try: print('vias %.0f mm f %.0f GHz'%(d*1e3,f/1e9),tr(.35e-3,.2e-3,.2e-3,4.3,.175e-3+.2e-3+d,f)[0])
        except Exception as e: print(d,f,'err',e)
