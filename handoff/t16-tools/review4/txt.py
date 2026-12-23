from lib import *
import random,pcbnew,re
R=random.Random(int(sys.argv[1])); bad=0;n=0
chars='WMmi.lA gj|@%&{}~_^()[]Qy01' ; uni='éΩ漢—…€ДЖ🙂ﬃ\u0300'
for it in range(int(sys.argv[2])):
    T=[]
    for i in range(12):
        s=''.join(R.choice(chars if R.random()<.8 else uni) for _ in range(R.randint(1,12)))
        if R.random()<.3: k=R.randint(0,len(s)); s=s[:k]+'\n'+s[k:]
        if '${' in s or '@{' in s: s='W'
        if R.random()<.15: s=R.choice(['~{ABC}','_{ABC}x','^{Wy}W','WWWW','————','漢漢漢','ggjjyy\nggjj','|||','  a  '])
        T.append(s)
    b=rect(0,0,200,200); 
    for i,s in enumerate(T):
        e=s.replace('\\','\\\\').replace('"','\\"').replace('\n','\\n')
        h=R.choice([.5,1,2]);w=round(h*R.choice([.4,.8,1,1.5,2.5]),3);t=round(h*R.choice([.05,.15,.25]),3)
        j=[x for x in (R.choice(['','left','right']),R.choice(['','top','bottom']),R.choice(['','mirror'])) if x]
        ef=f'(effects (font (size {h} {w}) (thickness {t}) {R.choice(["","(bold yes)"])} {R.choice(["","(italic yes)"])}) {"(justify "+" ".join(j)+")" if j else ""})'
        x=20+40*(i%4);y=20+50*(i//4);k=R.choice(['',' knockout'])
        an=R.choice([0,90,180,33,270,211])
        if R.random()<.5: b+=f'(gr_text "{e}" (at {x} {y} {an}) (layer "F.Cu"{k}) {ef})\n'
        else: b+=fp(x,y,f'(fp_text user "{e}" (at {R.choice([0,1])} 0 {R.choice([0,90,45])}{R.choice([""," unlocked"])}) (layer "F.Cu"{k}) {ef})',R.choice([0,90,180,30]))
    p=write(f'tx/t{sys.argv[1]}_{it}',b); r=tool('job',p,ex={'V':'1'})
    if 'REFUSED' in r: print(it,r[:200]);continue
    boxes=[[tuple(map(int,q.split(','))) for q in m.group(1).split()] for m in re.finditer(r'area \d+ .*pts(.*)',r)]
    bd=pcbnew.LoadBoard(p)
    items=[d for d in bd.GetDrawings() if d.GetClass()=='PCB_TEXT']+[g for f in bd.GetFootprints() for g in f.GraphicalItems() if g.GetClass()=='PCB_TEXT']
    for t in items:
        ps=pcbnew.SHAPE_POLY_SET(); t.TransformShapeToPolygon(ps,pcbnew.F_Cu,0,1000,pcbnew.ERROR_OUTSIDE)
        pts=[(ps.Outline(o).CPoint(k).x,ps.Outline(o).CPoint(k).y) for o in range(ps.OutlineCount()) for k in range(ps.Outline(o).PointCount())]
        if not pts: continue
        n+=1; best=None
        for q in boxes:
            if len(q)!=4: continue
            m=1e18
            for (x,y) in pts:
                for a in range(4):
                    A,B=q[a],q[(a+1)%4]; L=((B[0]-A[0])**2+(B[1]-A[1])**2)**.5
                    m=min(m,((B[0]-A[0])*(y-A[1])-(B[1]-A[1])*(x-A[0]))/L)
            best=m if best is None else max(best,m)
        if best is None or best<0:
            bad+=1
            if bad<8: print('OUT',best,repr(t.GetText()),t.GetTextSize(),t.GetTextThickness(),t.IsItalic(),t.IsKnockout() if hasattr(t,'IsKnockout') else '',t.GetTextAngle().AsDegrees(),t.GetHorizJustify(),t.GetVertJustify(),p)
print('texts',n,'bad',bad)
