from lib import *
import random,re,math,uuid
def gen(R):
    n4=R.random()<.5; layers=L4 if n4 else L2
    if n4 and R.random()<.5: layers=layers.replace('"In2.Cu" signal','"In2.Cu" power')
    cu=['F.Cu','In1.Cu','In2.Cu','B.Cu'] if n4 else ['F.Cu','B.Cu']
    U=lambda: str(uuid.UUID(int=R.getrandbits(128)))
    W=R.choice([24,30,36]);H=R.choice([18,24])
    nets=['GND']+['N%d'%i for i in range(R.randint(5,14))]
    b=''
    e=lambda x,y,X,Y:f'(gr_line (start {x} {y}) (end {X} {Y}) (stroke (width 0.1) (type solid)) (layer "Edge.Cuts"))\n'
    if R.random()<.5: b+=rect(0,0,W,H)
    else:
        b+=e(3,0,W,0)+e(W,0,W,H)+e(W,H,0,H)+e(0,H,0,3)+'(gr_arc (start 0 3) (mid 0.87868 0.87868) (end 3 0) (stroke (width 0.1) (type solid)) (layer "Edge.Cuts"))\n'
    cells=[(x,y) for x in range(3,W-2,5) for y in range(3,H-2,5)]; R.shuffle(cells)
    locked=[];grp=[]
    if R.random()<.5:
        x,y=cells.pop(); b+=f'(gr_circle (center {x} {y}) (end {x+1.2} {y}) (stroke (width 0.1) (type solid)) (fill no) (layer "Edge.Cuts"))\n'
    pads=[]
    def pad(num,x,y,net,side,pitch):
        s=R.random(); m=pitch*.75; a=R.choice([0,0,0,90,45,30]) if pitch>1.2 else 0
        w=round(R.uniform(.35,m),3);h=round(R.uniform(.35,m),3)
        if a not in(0,90): w=round(w*.8,3);h=round(h*.8,3)
        N=f'(net "{net}")' if net else ''
        ex=''
        if R.random()<.12: ex+=f'(clearance {R.choice([.1,.3,.4])})'
        if R.random()<.12: ex+=f'(zone_connect {R.choice([0,1,2,3])})'
        L=f'"{side}.Cu" "{side}.Mask"'
        if s<.3 and pitch>=1.2:
            d=round(R.uniform(.4,m-.35),3); D=round(d+R.uniform(.3,.5),3); D=min(D,m)
            sh=R.choice(['circle','oval','rect','roundrect'])
            o=f'(offset {round(R.uniform(-.1,.1),3)} 0)' if R.random()<.2 else ''
            dr=f'(drill {d} {o})'; DX=D
            if R.random()<.3: ex+='(remove_unused_layers yes)'+R.choice(['','(keep_end_layers yes)'])
            rr='(roundrect_rratio 0.2)' if sh=='roundrect' else ''
            return f'(pad "{num}" thru_hole {sh} (at {x} {y} {a}) (size {DX} {D}) {dr} (layers "*.Cu" "*.Mask") {rr} {N} {ex} (uuid "{U()}"))',None
        if s<.36 and pitch>=1.2:
            d=round(R.uniform(.5,m),3); 
            if R.random()<.4: d2=round(d*.6,3); return f'(pad "" np_thru_hole oval (at {x} {y} {a}) (size {d} {d2}) (drill oval {d} {d2}) (layers "*.Cu" "*.Mask") {ex})',None
            return f'(pad "" np_thru_hole circle (at {x} {y}) (size {d} {d}) (drill {d}) (layers "*.Cu" "*.Mask") {ex})',None
        if s<.5: return f'(pad "{num}" smd roundrect (at {x} {y} {a}) (size {w} {h}) (layers {L}) (roundrect_rratio 0.25) {R.choice(["","(chamfer_ratio 0.3) (chamfer top_left bottom_right)"])} {N} {ex} (uuid "{U()}"))',side
        if s<.6: return f'(pad "{num}" smd oval (at {x} {y} {a}) (size {w} {h}) (layers {L}) {N} {ex} (uuid "{U()}"))',side
        if s<.66: return f'(pad "{num}" smd trapezoid (at {x} {y} {a}) (size {w} {h}) (rect_delta 0 {round(w*.4,3)}) (layers {L}) {N} {ex} (uuid "{U()}"))',side
        if s<.75: return f'(pad "{num}" smd custom (at {x} {y} {a}) (size 0.3 0.3) (layers {L}) {N} {ex} (options (clearance outline) (anchor {R.choice(["rect","circle"])})) (primitives (gr_poly (pts (xy {-m/2:.3f} {-m/3:.3f}) (xy {m/2:.3f} {-m/3:.3f}) (xy {m/2:.3f} 0) (xy 0 0) (xy 0 {m/3:.3f}) (xy {-m/2:.3f} {m/3:.3f})) (width 0) (fill yes)) (gr_line (start 0 0) (end {m/3:.3f} {m/3:.3f}) (width 0.15))) (uuid "{U()}"))',side
        return f'(pad "{num}" smd rect (at {x} {y} {a}) (size {w} {h}) (layers {L}) {N} {ex} (uuid "{U()}"))',side
    for _ in range(min(len(cells)-3,R.randint(5,14))):
        x,y=cells.pop(); side=R.choice('FFB'); ang=R.choice([0,90,180,270,45,17])
        k=R.choice([1,2,2,4,6]); body=''
        pts={1:[(0,0,2.5)],2:[(-1,0,1.7),(1,0,1.7)],4:[(-.8,-.8,1.4),(.8,-.8,1.4),(-.8,.8,1.4),(.8,.8,1.4)],6:[(-.8,-.8,.75),(0,-.8,.75),(.8,-.8,.75),(-.8,.8,.75),(0,.8,.75),(.8,.8,.75)]}[k]
        for i,(px,py,pi) in enumerate(pts):
            net=R.choice(nets) if R.random()<.88 else ''
            t,sd=pad(i+1,px,py,net,side,pi); body+=t
            if net and i==0:
                r=math.radians(-ang); X=x+px*math.cos(r)-py*math.sin(r);Y=y+px*math.sin(r)+py*math.cos(r)
                if sd!=None or 'thru_hole' in t: pads.append((round(X,4),round(Y,4),net,sd or 'F'))
        ex=''
        if R.random()<.1: ex+=f'(clearance {R.choice([.15,.35])})'
        if R.random()<.1: ex+=f'(zone_connect {R.choice([0,2])})'
        b+=fp(x,y,body,ang,side+'.Cu',ex)
    # free corners for tracks: midpoints between cells
    def seg(x,y,X,Y,w,l,n,lk,u): return f'(segment (start {x:.4f} {y:.4f}) (end {X:.4f} {Y:.4f}) (width {w}) {"(locked yes)" if lk else ""} (layer "{l}") (net "{n}") (uuid "{u}"))\n'
    for X,Y,n,sd in pads:
        if R.random()<.5:
            u=U(); lk=R.random()<.4; an=R.choice([0,45,90,135,180,225,270,315]);l=2.0
            x2=X+l*math.cos(math.radians(an));y2=Y+l*math.sin(math.radians(an))
            if not(.8<x2<W-.8 and .8<y2<H-.8): continue
            b+=seg(X,Y,x2,y2,R.choice([.15,.25,.4]),sd+'.Cu',n,lk,u)
            if R.random()<.2: grp.append(u)
            if R.random()<.5:
                u=U();t=R.random();vt='';ls='"F.Cu" "B.Cu"';ex=''
                if n4 and t<.25: vt='blind';ls=f'"{sd}.Cu" "In{R.choice([1,2])}.Cu"'
                elif n4 and t<.4: ex='(remove_unused_layers yes) (keep_end_layers yes)'
                b+=f'(via {vt} (at {x2:.4f} {y2:.4f}) (size {R.choice([.5,.6,.7])}) (drill 0.3) (layers {ls}) {ex} {"(locked yes)" if R.random()<.4 else ""} (net "{n}") (uuid "{u}"))\n'
    if grp and R.random()<.8: b+=f'(group "g" (uuid "{U()}") (locked yes) (members {" ".join(chr(34)+g+chr(34) for g in grp)}))\n'
    def zone(net,lay,P,pr=0,extra='',cp=''): return f'(zone (net "{net}") (layers {lay}) (uuid "{U()}") (hatch edge 0.5) {"(priority %d)"%pr if pr else ""} (connect_pads {cp} (clearance 0.2)) (min_thickness 0.2) {extra} (fill yes (thermal_gap 0.3) (thermal_bridge_width 0.3)) (polygon (pts {" ".join("(xy %s %s)"%q for q in P)})))\n'
    if R.random()<.7:
        l=R.choice(cu); b+=zone('GND',f'"{l}"',[(-1,-1),(W+1,-1),(W+1,H+1),(-1,H+1)],0,'',R.choice(['','','yes','thru_hole_only','no']))
    if R.random()<.3:
        l=R.choice(cu); b+=zone(R.choice(nets),f'"{l}"',[(W/2,1),(W-1,1),(W-1,H/2),(W*.7,H/3)],2)
    if R.random()<.5 and cells:
        x,y=cells.pop(); f=R.choice([('not_allowed','not_allowed'),('allowed','not_allowed'),('not_allowed','allowed')]); la=' '.join(f'"{l}"' for l in R.sample(cu,R.randint(1,len(cu))))
        b+=f'(zone (net 0) (net_name "") (layers {la}) (uuid "{U()}") (hatch edge 0.5) (connect_pads (clearance 0)) (min_thickness 0.25) (keepout (tracks {f[0]}) (vias {f[1]}) (pads allowed) (copperpour allowed) (footprints allowed)) (fill (thermal_gap 0.5) (thermal_bridge_width 0.5)) (polygon (pts (xy {x-1.5} {y-1.5}) (xy {x+2} {y-1}) (xy {x+1} {y+1.8}))))\n'
    if R.random()<.4 and cells:
        x,y=cells.pop(); b+=f'(gr_text "R{R.randint(0,9)}é" (at {x} {y} {R.choice([0,90,30])}) (layer "{R.choice(["F","B"])}.Cu") (uuid "{U()}") (effects (font (size 0.8 0.8) (thickness 0.15))))\n'
    if R.random()<.4 and cells:
        x,y=cells.pop(); b+=R.choice([f'(gr_circle (center {x} {y}) (end {x+1} {y}) (stroke (width 0.2) (type solid)) (fill {R.choice(["yes","no"])}) (layer "F.Cu") (uuid "{U()}"))\n',f'(gr_arc (start {x-1} {y}) (mid {x} {y-1}) (end {x+1} {y}) (stroke (width 0.3) (type solid)) (layer "{R.choice(cu)}") (uuid "{U()}"))\n'])
    P=pro(rules={"min_clearance":R.choice([0,.1]),"min_hole_clearance":R.choice([.2,.25,.3]),"min_copper_edge_clearance":R.choice([.2,.3,.5]),"min_via_annular_width":.1,"min_through_hole_diameter":.2,"min_via_diameter":.4,"min_track_width":.1,"min_hole_to_hole":0.25},cls=[dict(name="HV",clearance=R.choice([.3,.5]),track_width=R.choice([.3,.5]),via_diameter=R.choice([.7,.8]),via_drill=.4,priority=0),dict(name="fine",clearance=.12,track_width=.15,priority=1)],pats=[dict(netclass="HV",pattern="N1*"),dict(netclass="fine",pattern="N[23]")],default=dict(clearance=R.choice([.15,.2]),track_width=.2))
    return b,P,layers
def cnt(d,ids=None): 
    return collections.Counter(v['type'] for v in d['violations'] if v['type'] not in SKIP)
def one(s):
    R=random.Random(s); b,P,L=gen(R); p=write(f'r/b{s}',b,P,L)
    o,r=route('',p,{'V':'1'},pr=False)
    if not o:
        m=re.search('REFUSED.*',r); return s,'REF',m.group(0) if m else r[-600:]
    use={m[1]:int(m[2]) for m in re.finditer(r"net \d+ '(.*)' use (\d+)",r)}
    m=re.search(r'outcome (\d) wires (\d+) vias (\d+) connections (\d+) unrouted (\d+) by_zones (\d+) nets (\d+) skipped (\d+) outside (\d+) zone_tracks (\d+)',r)
    oc,w,v,con,unr,byz,_,_,outs,zt=map(int,m.groups())
    d0=drc(p);d1=drc(o)
    un=0
    for q in d1['unconnected_items']:
        k=re.search(r'\[([^\]]*)\]',q['items'][0]['description'])
        if k and use.get(k[1])==0: un+=1
    c0,c1=cnt(d0),cnt(d1); new={k:c1[k]-c0[k] for k in c1 if c1[k]>c0[k]}
    return s,oc,dict(con=con,unr=unr,byz=byz,kicad=un,out=outs,zt=zt,new=new)
if __name__=='__main__':
    from multiprocessing import Pool
    a,b=int(sys.argv[1]),int(sys.argv[2])
    with Pool(4) as pl:
        for r in pl.imap(one,range(a,b)):
            f=''
            if r[1]!='REF' and (r[2]['kicad']!=r[2]['unr'] or set(r[2]['new'])-{'hole_to_hole'}): f='  <<<'
            print(*r,f,flush=True)
