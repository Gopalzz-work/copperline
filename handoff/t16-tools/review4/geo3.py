from lib import *
import random,re,math,pcbnew
from shapely.geometry import Polygon,LineString,Point,MultiPolygon
from shapely.ops import unary_union
from shapely import affinity
seed=int(sys.argv[1]);R=random.Random(seed);bad=0;n=0;worst=0
def poly(ps):
    out=[]
    for o in range(ps.OutlineCount()):
        L=ps.Outline(o); P=[(L.CPoint(k).x,L.CPoint(k).y) for k in range(L.PointCount())]
        if len(P)<3: continue
        H=[[(ps.Hole(o,h).CPoint(k).x,ps.Hole(o,h).CPoint(k).y) for k in range(ps.Hole(o,h).PointCount())] for h in range(ps.HoleCount(o))]
        out.append(Polygon(P,H).buffer(0))
    return unary_union(out)
def shp(w,pts): 
    return Polygon(pts).buffer(0) if w==0 else (Point(pts[0]) if len(pts)==1 else LineString(pts)).buffer(w/2,quad_segs=64)
def shape(k):
    w=round(R.uniform(.3,3),3);h=round(R.uniform(.3,3),3)
    s=R.choice(['circle','rect','oval','trapezoid','roundrect','chamf','custom'])
    if s=='circle': return f'circle',f'(size {w} {R.choice([w,h])})',''
    if s in('rect','oval'): return s,f'(size {w} {h})',''
    if s=='trapezoid': return s,f'(size {w} {h})',R.choice([f'(rect_delta 0 {round(R.uniform(-.8,.8)*w,3)})',f'(rect_delta {round(R.uniform(-.8,.8)*h,3)} 0)'])
    if s=='roundrect': return s,f'(size {w} {h})',f'(roundrect_rratio {round(R.uniform(0,.5),3)})'
    if s=='chamf':
        c=' '.join(R.sample(['top_left','top_right','bottom_left','bottom_right'],R.randint(1,4)))
        return 'roundrect',f'(size {w} {h})',f'(roundrect_rratio {R.choice([0,.2])}) (chamfer_ratio {round(R.uniform(.05,.5),3)}) (chamfer {c})'
    pr=''
    for _ in range(R.randint(1,3)):
        a,b,c,d,e,f=[round(R.uniform(-2.5,2.5),3) for _ in range(6)]; q=R.choice([0,.1,.3])
        pr+=R.choice([f'(gr_line (start 0 0) (end {c} {d}) (width .2))',f'(gr_circle (center {a} {b}) (end {c} {d}) (width {q or .1}) (fill {R.choice(["yes","no"])}))',f'(gr_rect (start {a} {b}) (end {c} {d}) (width {q or .1}) (fill {R.choice(["yes","no"])}))',f'(gr_poly (pts (xy {a} {b}) (xy {c} {d}) (xy {e} {f})) (width {q}) (fill yes))',f'(gr_arc (start {a} {b}) (mid {c} {d}) (end {e} {f}) (width .2))' if abs((c-a)*(f-b)-(d-b)*(e-a))>.5 else '',f'(gr_curve (pts (xy {a} {b}) (xy {c} {d}) (xy {e} {f}) (xy 0 0)) (width .2))'])
    return 'custom',f'(size {w} {w})',f'(options (clearance outline) (anchor {R.choice(["rect","circle"])})) (primitives {pr})'
CU=['F.Cu','In1.Cu','In2.Cu','B.Cu']
for it in range(int(sys.argv[2])):
    b=rect(0,0,400,400); hc=R.choice([0,.25,.6]);ec=R.choice([0,.3,.8])
    for i in range(16):
        x=30+90*(i%4)+R.random();y=30+90*(i//4)+R.random();a=R.choice([0,0,90,45,round(R.uniform(0,360),2)])
        s,z,ex=shape(0); t=R.random(); cl=R.choice(['','','(clearance 0.45)','(clearance 0.05)']); net=R.choice(['(net "A%d")'%i,'(net "H%d")'%i,''])
        if t<.35: ty,l,dr='smd','"F.Cu" "F.Mask"',''
        else:
            ty=R.choice(['thru_hole','thru_hole','np_thru_hole']); l='"*.Cu" "*.Mask"'
            d=round(R.uniform(.2,2.5),3);d2=round(R.uniform(.2,2.5),3); of=f'(offset {round(R.uniform(-.7,.7),3)} {round(R.uniform(-.7,.7),3)})' if R.random()<.4 else ''
            dr=f'(drill {"oval %s %s"%(d,d2) if R.random()<.4 else d} {of})'
            if ty=='thru_hole' and R.random()<.4: dr+=' (remove_unused_layers yes)'+R.choice(['','(keep_end_layers yes)'])
            if ty=='thru_hole' and False: dr+=f' (backdrill (size {max(d,d2)+.4:.3f}) (layers "B.Cu" "In2.Cu"))'
            if ty=='np_thru_hole': net=''
        ps=''
        if ty=='thru_hole' and R.random()<.35:
            def sl(L): 
                q=shape(0); 
                while q[0]=='custom': q=shape(0)
                return f'(layer "{L}" (shape {q[0]}) {q[1]} {q[2]})'
            ps=R.choice([f'(padstack (mode front_inner_back) {sl("Inner")} {sl("B.Cu")})',f'(padstack (mode custom) {sl("In1.Cu")} {sl("In2.Cu")} {sl("B.Cu")})'])
        b+=fp(round(x,4),round(y,4),f'(pad "1" {ty} {s} (at {R.choice([0,1.5])} 0 {a}) {z} {dr} (layers {l}) {ex} {net} {cl} {ps})',R.choice([0,90,30,217]),R.choice(['F.Cu','F.Cu','B.Cu']),R.choice(['','','(clearance 0.33)']))
    p=write(f'g/g{seed}_{it}',b,pro({"min_hole_clearance":hc,"min_copper_edge_clearance":ec,"min_via_annular_width":.1},cls=[dict(name='H',clearance=.5,priority=0)],pats=[dict(netclass='H',pattern='H*')]),L4)
    r=tool('job',p,ex={'V':'1','G':'1'})
    if 'REFUSED' in r: print(it,p,re.search('REFUSED.*',r).group(0)); continue
    cls={int(m[1]):(m[2],int(m[3])) for m in re.finditer(r"net (\d+) '(.*)' use \d+ w -?\d+ c (-?\d+)",r)}; dflt=[c for a,c in cls.values() if a=='-none-'][0]
    P=[];
    for m in re.finditer(r"pad (\d+) net (-?\d+) clr (\d+) .*pos (-?\d+) (-?\d+)",r):
        net=int(m[2]);c=int(m[3]) or (cls[net][1] if net>=0 else dflt); P.append([c,(int(m[4]),int(m[5])),[]])
    for m in re.finditer(r"cu (\d+) layers (\w+) hole (\d) w (\d+) pts(.*)",r): P[int(m[1])][2].append((int(m[2],16),shp(int(m[4]),[tuple(map(int,q.split(','))) for q in m[5].split()])))
    A=[(int(m[1],16),int(m[2]),shp(int(m[3]),[tuple(map(int,q.split(','))) for q in m[4].split()])) for m in re.finditer(r"area \d+ layers (\w+) t1 v1 clr (\d+) w (\d+) pts(.*)",r)]
    bd=pcbnew.LoadBoard(p); ds=bd.GetDesignSettings(); lay=[bd.GetLayerID(c) for c in CU]
    for f in bd.GetFootprints():
        for pd in f.Pads():
            hole=None
            if pd.GetDrillSizeX()>0:
                h=pcbnew.SHAPE_POLY_SET(); pd.TransformHoleToPolygon(h,0,500,pcbnew.ERROR_INSIDE); hole=poly(h)
            ctr=(pd.GetPosition().x,pd.GetPosition().y); own=pd.GetOwnClearance(lay[0]) if pd.GetAttribute()!=pcbnew.PAD_ATTRIB_NPTH else max(200000,pd.GetLocalClearance() or 0)
            for li,L in enumerate(lay):
                k=None
                if pd.IsOnLayer(L) and pd.FlashLayer(L) or (pd.IsOnLayer(L) and pd.ConditionallyFlashed(L)):
                    s=pcbnew.SHAPE_POLY_SET(); pd.TransformShapeToPolygon(s,L,0,500,pcbnew.ERROR_INSIDE); k=poly(s)
                need=[]
                if k is not None and not k.is_empty: need.append(k.buffer(own))
                if hole is not None:
                    q=ds.m_HoleClearance
                    if pd.GetAttribute()==pcbnew.PAD_ATTRIB_NPTH and pd.GetDrillSizeX()!=pd.GetDrillSizeY(): q=max(q,ds.m_CopperEdgeClearance)
                    if pd.GetAttribute()==pcbnew.PAD_ATTRIB_NPTH: q=max(q,own) if (k is None or k.is_empty) else q
                    need.append(hole.buffer(q))
                if not need: continue
                need=unary_union(need); n+=1
                have=[c[1].buffer(q[0]) for q in P for c in q[2] if c[0]>>li&1 and Point(q[1]).distance(Point(ctr))<8e6]+[a[2].buffer(a[1]) for a in A if a[0]>>li&1 and a[2].distance(Point(ctr))<8e6]
                rest=need.difference(unary_union(have)) if have else need
                e=rest.buffer(-2500)
                if not e.is_empty:
                    bad+=1
                    if bad<14: print('LESS',pd.GetShape(lay[li]),p,f.GetReference(),CU[li],'missing mm2',e.area/1e12,'own',own)
                if k is not None and not k.is_empty:
                    core=[c[1] for q in P for c in q[2] if c[0]>>li&1 and Point(q[1]).distance(Point(ctr))<8e6]
                    if core:
                        ex=unary_union(core).difference(k.buffer(12000)); 
                        if not ex.is_empty and ex.area>1e6:
                            bad+=1
                            if bad<14: print('MORE',pd.GetShape(lay[li]),p,f.GetReference(),CU[li],ex.area/1e12)
print('checked',n,'bad',bad)
