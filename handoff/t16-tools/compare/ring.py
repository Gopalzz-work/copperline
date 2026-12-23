import pcbnew,json
from shapely.geometry import Polygon
def P(q,l,e=pcbnew.ERROR_OUTSIDE):
    ps=pcbnew.SHAPE_POLY_SET(); q.TransformShapeToPolygon(ps,l,0,50,e); r=[]
    for i in range(ps.OutlineCount()):
        f=lambda o:[(o.CPoint(z).x,o.CPoint(z).y) for z in range(o.PointCount())]
        r.append(Polygon(f(ps.Outline(i)),[f(ps.Hole(i,h)) for h in range(ps.HoleCount(i))]))
    return r
for p,i,k in (('k601/t1008',1,4),('k602/t561',1,6)):
    b=pcbnew.LoadBoard(p+'.kicad_pcb'); it=[q for F in b.Footprints() for q in F.Pads()]+list(b.GetTracks())
    a=P(it[i],0); t=P(it[k],0)
    print([ (x.area/1e12,len(x.interiors),x.is_valid) for x in a],[x.distance(t[0]) for x in a],[x.buffer(0).intersection(t[0]).area for x in a], it[i].GetEffectivePolygon(0,pcbnew.ERROR_INSIDE).Area()/1e12)
    e=it[i].GetEffectiveShape(0); print(type(e), e.Collide(it[k].GetEffectiveShape(0)), it[k].HitTest(it[i].GetPosition()))
