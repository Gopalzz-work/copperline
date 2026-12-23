import sys,subprocess,pcbnew,os
from geo import poly,shp
from shapely.ops import unary_union
for f in sys.argv[1:]:
    subprocess.run(['./job',f,f[:-3]+'pro','o.dsn','d'],capture_output=True)   # no tracks kept
    b=pcbnew.LoadBoard(f); cu=list(b.GetEnabledLayers().CuStack()); C=[[] for _ in cu]
    for l in open('dump.txt'):
        t=l.split()
        if l[0]=='C':
            g=shp(int(t[3]),[tuple(map(int,q.split(','))) for q in t[4:]])
            for k in range(len(cu)):
                if int(t[2])>>k&1: C[k].append(g)
    r=[]
    for k,l in enumerate(cu):
        s=pcbnew.SHAPE_POLY_SET()
        for p in b.GetPads():
            if p.IsOnLayer(l): p.TransformShapeToPolygon(s,l,0,500,pcbnew.ERROR_INSIDE)
        s.Simplify(); K=poly(s); U=unary_union(C[k])
        r.append((round(U.difference(K.buffer(1500)).buffer(-500).area/1e6),round(K.difference(U.buffer(50)).area/1e6)))
    print(os.path.basename(f),r)
