from sda import *
um=1e-6
for nb in (4,6):
    L=Line(293*um,[(1230*um,3),(4980*um,1.0)],[(3020*um,3)],False,nb=nb); size=(293+2*6210+3020+10)*um
    f=0.0995*c0/np.sqrt(3)/size; a=L.solve(1e7); b=L.solve(f); print("f %.6g"%f,b[1]/a[1]-1,np.sqrt(b[0]/a[0])-1, "/size^1.5(ours)",(b[1]/a[1]-1)/0.0995**1.5)
