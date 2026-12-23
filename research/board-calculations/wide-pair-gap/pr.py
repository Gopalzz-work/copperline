import sys; sys.path.insert(0,'.')
from sda import *
import warnings; warnings.filterwarnings('ignore')
for w,h1,h2,e1,e2,g in((88.8e-6,30e-6,570e-6,1.26,3.,8.268e-3),(.2e-3,.2e-3,.4e-3,3.5,4.3,10e-3),(.2e-3,.1e-3,.5e-3,3.0,4.3,7e-3)):
    b=h1+h2; p=Pair(w,g,h1,h2,e1,e2,3*b,amax=80); sz=w+2*h1+h2; print('gap/b',round(g/b,2),[(a[0],round(float(a[1]),4),round(float(a[2]),2),a[3]) if a[1] else a for a in run(p,sz,max(e1,e2),(.004,.03,.05,.06,.07,.08,.09,.095,.0985),g0=np.sqrt(max(e1,e2))*.93)])
