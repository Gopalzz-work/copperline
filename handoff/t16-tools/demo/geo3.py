import sys,subprocess,pcbnew,os
from geo import poly,shp
f=sys.argv[1]; subprocess.run(['./job',f,f[:-3]+'pro','o.dsn','d'],capture_output=True)
b=pcbnew.LoadBoard(f); C={}
for l in open('dump.txt'):
    t=l.split()
    if l[0]=='C' and int(t[2])&1: C.setdefault(int(t[1]),[]).append((shp(int(t[3]),[tuple(map(int,q.split(','))) for q in t[4:]]),len(t)-4,int(t[3])))
s=pcbnew.SHAPE_POLY_SET()
for p in b.GetPads():
    if p.IsOnLayer(0): p.TransformShapeToPolygon(s,0,0,500,pcbnew.ERROR_INSIDE)
s.Simplify(); K=poly(s); r=[]
for i,c in C.items():
    for g,n,w in c:
        a=g.difference(K); r.append((round(a.area/1e6),round(a.area/g.area*100,2),i,n,w,[round(x/1e6,3) for x in g.bounds]))
r.sort(key=lambda x:-x[0])
from collections import Counter
print(r[:8]); print(Counter((n,w>0) for a,_,_,n,w,_ in r if a>300))
