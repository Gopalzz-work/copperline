# compare job geometry with pcbnew
import sys,subprocess,pcbnew,os
from shapely.geometry import Polygon,LineString,Point,MultiPolygon
from shapely.ops import unary_union
from shapely.strtree import STRtree
def poly(ps):
    out=[]
    for i in range(ps.OutlineCount()):
        o=ps.Outline(i); P=Polygon([(o.CPoint(k).x,o.CPoint(k).y) for k in range(o.PointCount())],[[(h.CPoint(k).x,h.CPoint(k).y) for k in range(h.PointCount())] for h in [ps.Hole(i,j) for j in range(ps.HoleCount(i))]])
        out.append(P if P.is_valid else P.buffer(0))
    return unary_union(out)
def shp(w,pts):
    if w==0:
        p=Polygon(pts); return p if p.is_valid else p.buffer(0)
    return (Point(pts[0]) if len(pts)==1 else LineString(pts)).buffer(w/2,64)
def run(f,opt='kd'):
    r=subprocess.run(['./job',f,f[:-3]+'pro','o.dsn',opt],capture_output=True,text=True)
    if 'ok' not in r.stdout: print(f,r.stdout,r.stderr[:300]); return
    b=pcbnew.LoadBoard(f); pads={}; keep=[]; edges=[]; copper={}
    for l in open('dump.txt'):
        t=l.split()
        if l[0]=='P': pads[int(t[1])]=(int(t[2]),int(t[3]),int(t[4]))
        elif l[0] in'CKE':
            pts=[tuple(map(int,q.split(','))) for q in t[4:]]
            if l[0]=='C': copper.setdefault(int(t[1]),[]).append((int(t[2]),shp(int(t[3]),pts)))
            elif l[0]=='K': keep.append((int(t[1]),int(t[2]),shp(int(t[3]),pts)))
            else: edges.append((int(t[1]),Polygon(pts)))
    cu=list(b.GetEnabledLayers().CuStack()); n=len(cu)
    # expected
    exp=[]; mx={'miss':0,'extra':0}; bad=0
    bylayer=[[] for _ in cu]
    for i,c in copper.items():
        for L,s in c:
            for k in range(n):
                if L>>k&1: bylayer[k].append((i,s))
    trees=[STRtree([s for _,s in x]) for x in bylayer]; ktree=STRtree([k[2] for k in keep])
    err=2000
    for p in b.GetPads():
        for k,l in enumerate(cu):
            if not p.IsOnLayer(l): continue
            if p.GetAttribute()==pcbnew.PAD_ATTRIB_NPTH and p.GetSize(l).x<=p.GetDrillSize().x and p.GetSize(l).y<=p.GetDrillSize().y: continue
            ps=pcbnew.SHAPE_POLY_SET(); p.TransformShapeToPolygon(ps,l,0,500,pcbnew.ERROR_OUTSIDE); e=poly(ps)
            idx=[j for j in trees[k].query(e) if bylayer[k][j][1].intersects(e)]
            got=unary_union([bylayer[k][j][1] for j in idx]+[keep[j][2] for j in ktree.query(e) if keep[j][1]>>k&1]) 
            miss=e.difference(got.buffer(3)); 
            m=miss.buffer(-err/2).area
            if m>0: bad+=1; print('  MISSING',p.GetParentFootprint().GetReference(),p.GetNumber(),b.GetLayerName(l),p.GetShape(l),round(miss.area/1e6),miss.bounds)
            # extra: the shapes of the pad with the most overlap
            if idx and p.GetShape(l)!=pcbnew.PAD_SHAPE_CUSTOM:
                best=max({bylayer[k][j][0] for j in idx},key=lambda q:unary_union([s for a,s in [bylayer[k][j] for j in idx] if a==q]).intersection(e).area)
                g=unary_union([s for a,s in [bylayer[k][j] for j in idx] if a==best]); x=g.difference(e.buffer(6000))
                if x.area>0: mx['extra']+=1
                if x.area>1e9 and mx['extra']<4: print('  EXTRA',p.GetParentFootprint().GetReference(),p.GetNumber(),b.GetLayerName(l),p.GetShape(l),p.GetDrillSize().x,p.GetSize(l),x.bounds)
    # outline
    o=pcbnew.SHAPE_POLY_SET(); ok=b.GetBoardPolygonOutlines(o,False); E=poly(o)
    mine=[q for h,q in edges if not h][0]
    for h,q in edges:
        if h: mine=mine.difference(q)
    d=mine.symmetric_difference(E).buffer(-3000).area
    # npth holes in keepouts
    ho=0
    for p in b.GetPads():
        if p.GetDrillSize().x and p.GetAttribute()==pcbnew.PAD_ATTRIB_NPTH:
            s=pcbnew.SHAPE_POLY_SET(); p.TransformHoleToPolygon(s,0,500,pcbnew.ERROR_INSIDE); e=poly(s)
            for k in range(n):
                g=unary_union([keep[j][2] for j in ktree.query(e) if keep[j][1]>>k&1]+[bylayer[k][j][1] for j in trees[k].query(e)])
                if e.difference(g.buffer(1000)).area>1: ho+=1
    # copper drawings and texts
    dr=0;nd=0
    for it in list(b.GetDrawings())+[g for q in b.GetFootprints() for g in list(q.GraphicalItems())+[z for z in q.GetFields() if z.IsVisible()]]:
        if it.GetLayer() in cu and it.GetClass() in('PCB_SHAPE','PCB_TEXT','PCB_FIELD'):
            s=pcbnew.SHAPE_POLY_SET(); nd+=1
            if it.GetClass()=='PCB_SHAPE': it.TransformShapeToPolygon(s,it.GetLayer(),0,500,pcbnew.ERROR_INSIDE)
            else: it.TransformTextToPolySet(s,0,500,pcbnew.ERROR_INSIDE)
            e=poly(s); k=cu.index(it.GetLayer()); g=unary_union([keep[j][2] for j in ktree.query(e) if keep[j][1]>>k&1])
            if e.difference(g.buffer(1000)).area>1: dr+=1; print('  DRAWING',it.GetClass(),e.bounds,e.difference(g).area/1e6)
    print(os.path.basename(f),'pads',len(b.GetPads()),'missing',bad,'extra',mx['extra'],'outline',ok,round(d/1e6),'npth',ho,'drawings',nd,'bad',dr)
if __name__=='__main__':
    for f in sys.argv[1:]: run(f)
