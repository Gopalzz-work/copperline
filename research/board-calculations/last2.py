from sda import *
um=1e-6
for nb in (2,3):
  for even in (True,False):
    L=Line(100*um,[(1230*um,3),(4980*um,1.0)],[(3020*um,3)],False,gap=100*um,even=even,nb=nb)
    a=L.solve(1e7); b=L.solve(1.093e9); print(nb,even,b[1]/a[1]-1,np.sqrt(b[0]/a[0])-1,a)
print(.1*c0/np.sqrt(3)/(15755e-6))
