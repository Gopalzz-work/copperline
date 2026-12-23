from lib import *
import pcbnew,math
def circ(a,b,c):
    (x1,y1),(x2,y2),(x3,y3)=a,b,c; d=2*(x1*(y2-y3)+x2*(y3-y1)+x3*(y1-y2))
    ux=((x1*x1+y1*y1)*(y2-y3)+(x2*x2+y2*y2)*(y3-y1)+(x3*x3+y3*y3)*(y1-y2))/d; uy=((x1*x1+y1*y1)*(x3-x2)+(x2*x2+y2*y2)*(x1-x3)+(x3*x3+y3*y3)*(x2-x1))/d
    return ux,uy,math.hypot(x1-ux,y1-uy)
T=[((-.433,-1.598),(1.904,-.541),(-2.455,-.036)),((1.765,-2.24),(.751,-.517),(.447,-1.961)),((-1.615,.367),(2.348,-1.195),(1.766,1.07))]
b=rect(-10,-10,20,14)
for a in T:
    b+='(gr_arc (start %s %s) (mid %s %s) (end %s %s) (stroke (width .2) (type solid)) (layer "F.Cu"))\n'%(a[0]+a[1]+a[2])
    b+=fp(0,0,'(pad "1" smd custom (at 0 0 0) (size 0.1 0.1)  (layers "F.Cu") (options (clearance outline) (anchor circle)) (primitives (gr_arc (start %s %s) (mid %s %s) (end %s %s) (width .2))))'%(a[0]+a[1]+a[2]))
p=write('arc',b); bd=pcbnew.LoadBoard(p)
for d in bd.GetDrawings():
    if d.GetLayer()==pcbnew.F_Cu:
        c=d.GetCenter(); a=[(d.GetStart().x/1e6,d.GetStart().y/1e6),(d.GetArcMid().x/1e6,d.GetArcMid().y/1e6),(d.GetEnd().x/1e6,d.GetEnd().y/1e6)]
        bb=d.GetEffectiveShape().BBox(0); print(a,'kicad c',c.x/1e6,c.y/1e6,'r',d.GetRadius()/1e6,'angle',d.GetArcAngle().AsDegrees(),'mine',circ(*a),'bb',[v/1e6 for v in(bb.GetX(),bb.GetY(),bb.GetRight(),bb.GetBottom())])
for f in bd.GetFootprints():
    pd=f.Pads()[0]; bb=pd.GetEffectiveShape(pcbnew.F_Cu).BBox(0); print('pad bb',[v/1e6 for v in(bb.GetX(),bb.GetY(),bb.GetRight(),bb.GetBottom())])
