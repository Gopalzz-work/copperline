import pcbnew,sys,json
from shapely.geometry import Polygon,LineString,Point
for p in sys.argv[1:]:
    b=pcbnew.LoadBoard(p); b.BuildConnectivity(); c=b.GetConnectivity(); c.RecalculateRatsnest()
    it=[q for F in b.Footprints() for q in F.Pads()]+list(b.GetTracks())
    n=len(it); con={}
    for i in range(n): con[i]={x.m_Uuid.AsString() for x in c.GetConnectedItems(it[i])}
    for i in range(n):
        for k in range(i+1,n):
            L=[l for l in (pcbnew.F_Cu,pcbnew.In1_Cu,pcbnew.In2_Cu,pcbnew.B_Cu) if it[i].IsOnLayer(l) and it[k].IsOnLayer(l)]
            if not L: continue
            for l in L:
                A,B=it[i].GetEffectiveShape(l),it[k].GetEffectiveShape(l)
                hit0=A.Collide(B,0); hit=A.Collide(B,5000); hitn=A.Collide(B,1)
                joined=it[k].m_Uuid.AsString() in con[i]
                P=[]
                for q in (it[i],it[k]):
                    ps=pcbnew.SHAPE_POLY_SET(); q.TransformShapeToPolygon(ps,l,0,50,pcbnew.ERROR_OUTSIDE); o=ps.Outline(0); P.append(Polygon([(o.CPoint(z).x,o.CPoint(z).y) for z in range(o.PointCount())]))
                d=P[0].distance(P[1])
                if joined and d>0 or (not joined and d<8000): print(p,i,k,l,'joined',joined,'collide0',hit0,'dist nm',d,it[i].GetClass(),it[k].GetClass(), 'depth',P[0].intersection(P[1]).area)
