import random, json, os, subprocess, sys, math
from shapely.geometry import Point, LineString, Polygon, MultiPolygon
from shapely.ops import unary_union
seed=int(sys.argv[1]); N=int(sys.argv[2]); random.seed(seed)
W='/tmp/w4/k%d'%seed; os.makedirs(W,exist_ok=True)
R=random.random; U=random.uniform; C=random.choice
LAY=['F.Cu','In1.Cu','In2.Cu','B.Cu']
uid=[0]
def uu():
    uid[0]+=1; return '(uuid "%08x-0000-4000-8000-000000000000")'%uid[0]
NETS=['A','B','C','D','E']
def f(v): return ('%.6f'%v).rstrip('0').rstrip('.')
def arc3(ox,oy,sp):
    while 1:
        a,b=[(U(-sp,sp),U(-sp,sp)) for _ in range(2)]
        L=math.dist(a,b)
        if L<.05: continue
        # radius and side
        r=max(L/2*U(1.0001,3),.05); h=math.sqrt(max(r*r-L*L/4,0))*C([1,-1]); mx,my=(a[0]+b[0])/2,(a[1]+b[1])/2
        nx,ny=-(b[1]-a[1])/L,(b[0]-a[0])/L; cx,cy=mx+nx*h,my+ny*h
        sg=C([1,-1]); m=(cx+sg*nx*r,cy+sg*ny*r)
        return ['%s %s'%(f(ox+p[0]),f(oy+p[1])) for p in (a,m,b)]
def layers_smd(): return C(['"F.Cu"','"B.Cu"','"F.Cu" "F.Mask"'])
def prim(s):
    k=C(['line','arc','circle','rect','poly','curve'])
    p=lambda:(f(U(-s,s)),f(U(-s,s)))
    w=C([0,.1,.2,.3]); 
    if k in('line','arc','curve') and w==0: w=.1
    fl=C(['yes','no'])
    if w==0: fl='yes'
    if k=='line': return '(gr_line (start %s %s) (end %s %s) (width %s))'%(*p(),*p(),w)
    if k=='arc': return '(gr_arc (start %s) (mid %s) (end %s) (width %s))'%(*arc3(0,0,s),w)
    if k=='curve': return '(gr_curve (pts (xy %s %s) (xy %s %s) (xy %s %s) (xy %s %s)) (width %s))'%(*p(),*p(),*p(),*p(),w)
    if k=='circle': 
        return '(gr_circle (center %s %s) (end %s %s) (width %s) (fill %s))'%(*p(),*p(),w,fl)
    if k=='rect': return '(gr_rect (start %s %s) (end %s %s) (width %s) (fill %s))'%(*p(),*p(),w,fl)
    a=sorted(U(0,2*math.pi) for _ in range(random.randint(3,6)))
    return '(gr_poly (pts %s) (width %s) (fill %s))'%(' '.join('(xy %s %s)'%(f(s*math.cos(t)*U(.4,1)),f(s*math.sin(t)*U(.4,1))) for t in a),w,fl)
def pad(num,x,y,ang,padang):
    t=C(['smd','smd','thru_hole','thru_hole','np_thru_hole','connect'])
    sh=C(['circle','rect','oval','trapezoid','roundrect','roundrect','custom'])
    sx,sy=U(.4,2.5),U(.4,2.5)
    s='(pad "%s" %s %s (at %s %s %s) '%(num,t,sh,f(x),f(y),f(padang))
    if sh=='circle': sy=sx
    if sh=='custom': sx=sy=U(.3,.8)
    s+='(size %s %s) '%(f(sx),f(sy))
    if sh=='trapezoid':
        d=U(0,min(sx,sy)*.8); s+='(rect_delta %s %s) '%((f(d),0) if R()<.5 else (0,f(d)))
    if t in('thru_hole','np_thru_hole'):
        off=' (offset %s %s)'%(f(U(-.08,.08)*min(sx,sy)),f(U(-.08,.08)*min(sx,sy))) if R()<.3 else ''
        if R()<.4: s+='(drill oval %s %s%s) '%(f(U(.1,sx*.7)),f(U(.1,sy*.7)),off)
        else: s+='(drill %s%s) '%(f(U(.1,min(sx,sy)*.75)),off)
        s+='(layers "*.Cu" "*.Mask") '
        if t=='thru_hole' and R()<.4: s+='(remove_unused_layers yes) (keep_end_layers %s) '%C(['yes','no'])
    else:
        if R()<.2: s+='(drill (offset %s %s)) '%(f(U(-.4,.4)),f(U(-.4,.4)))
        s+='(layers %s) '%layers_smd()
    if sh=='roundrect' or R()<0: s+='(roundrect_rratio %s) '%f(C([0,.1,.25,.5,U(0,.5)]))
    if sh=='roundrect' and R()<.5: s+='(chamfer_ratio %s) (chamfer %s) '%(f(U(.05,.5)),' '.join(random.sample(['top_left','top_right','bottom_left','bottom_right'],random.randint(1,4))))
    if t!='np_thru_hole' and R()<.8: s+='(net "%s") '%C(NETS)
    if R()<.25: s+='(clearance %s) '%f(U(0,.9))
    if R()<.2: s+='(zone_connect %d) '%C([0,1,2])
    if sh=='custom':
        s+='(options (clearance outline) (anchor %s)) (primitives %s) '%(C(['circle','rect']),' '.join(prim(1.2) for _ in range(random.randint(1,3))))
    if t=='thru_hole' and sh!='custom' and R()<.25:
        a,b=U(1.8,2.6),U(1.8,2.6)
        s+='(padstack (mode front_inner_back) (layer "Inner" (shape %s) (size %s %s)) (layer "B.Cu" (shape %s) (size %s %s) (offset %s %s))) '%(C(['circle','rect']),f(a),f(a),C(['rect','oval']),f(b),f(U(1.8,2.6)),f(U(-.01,.01)),f(U(-.01,.01)))
    elif t=='thru_hole' and R()<.1: s+='(backdrill (size %s) (layers "B.Cu" "In2.Cu")) '%f(U(1,2.4))
    return s+uu()+')'
def edges():
    k=C(['rect','poly','arc','circle','round'])
    st='(stroke (width %s) (type solid))'%C([0.05,.1,.3]); L='(layer "Edge.Cuts")'
    out=[]
    if k=='rect': out=['(gr_rect (start 0 0) (end 40 30) %s (fill no) %s %s)'%(st,L,uu())]
    elif k=='round': out=['(gr_rect (start 0 0) (end 40 30) (radius %s) %s (fill no) %s %s)'%(f(U(1,8)),st,L,uu())]
    elif k=='circle': out=['(gr_circle (center 20 15) (end %s 15) %s (fill no) %s %s)'%(f(U(37,42)),st,L,uu())]
    elif k=='poly': out=['(gr_poly (pts (xy 0 0) (xy 40 %s) (xy %s 30) (xy %s %s) (xy 0 30)) %s (fill no) %s %s)'%(f(U(0,3)),f(U(30,40)),f(U(12,28)),f(U(18,29)),st,L,uu())]
    else:
        m=U(-3,3)
        out=['(gr_line (start 0 0) (end 40 0) %s %s %s)'%(st,L,uu()),'(gr_arc (start 40 0) (mid %s 15) (end 40 30) %s %s %s)'%(f(40+m),st,L,uu()),'(gr_line (start 0 30) (end 40 30) %s %s %s)'%(st,L,uu()),'(gr_curve (pts (xy 0 30) (xy %s 20) (xy %s 10) (xy 0 0)) %s %s %s)'%(f(U(-3,4)),f(U(-3,4)),st,L,uu())]
    for _ in range(random.randint(0,2)):
        x,y=U(8,32),U(8,22)
        out.append(C(['(gr_circle (center %s %s) (end %s %s) %s (fill no) %s %s)'%(f(x),f(y),f(x+U(.3,1.5)),f(y),st,L,uu()),'(gr_rect (start %s %s) (end %s %s) %s (fill no) %s %s)'%(f(x),f(y),f(x+U(.5,2)),f(y+U(.5,2)),st,L,uu())]))
    return out
def graphic(net=True):
    k=C(['line','arc','circle','rect','poly','curve'])
    x,y=U(4,36),U(4,26); q=lambda:(f(x+U(-2,2)),f(y+U(-2,2)))
    st='(stroke (width %s) (type %s))'%(C([.1,.2,.4]),C(['solid','dash'])); fl='(fill %s)'%C(['yes','no','hatch'])
    ly='(layer "%s")'%C(LAY) if R()<.8 else C(['(layers "F.Cu" "F.Mask")','(layers "B.Cu" "B.Mask")'])
    n='(net "%s")'%C(NETS[:1]) if R()<.3 else ''
    if k=='line': b='(gr_line (start %s %s) (end %s %s)'%(*q(),*q())
    if k=='arc': b='(gr_arc (start %s) (mid %s) (end %s)'%tuple(arc3(x,y,2))
    if k=='curve': b='(gr_curve (pts (xy %s %s) (xy %s %s) (xy %s %s) (xy %s %s))'%(*q(),*q(),*q(),*q())
    if k=='circle': b='(gr_circle (center %s %s) (end %s %s)'%(*q(),*q())
    if k=='rect': b='(gr_rect (start %s %s) (end %s %s)'%(*q(),*q())
    if k=='poly': b='(gr_poly (pts %s)'%' '.join('(xy %s %s)'%q() for _ in range(4))
    if k in('line','arc','curve'): fl=''
    return ' '.join([b,st,fl,ly,n,uu()])+')'
def text():
    j=C(['','(justify left)','(justify right)','(justify left top)','(justify bottom)','(justify mirror)','(justify left mirror)'])
    kn=' knockout' if R()<.3 else ''
    face='(face "%s")'%C(['DejaVu Sans','Liberation Sans','Arial','DejaVu Serif']) if R()<.4 else ''
    return '(gr_text "%s" (at %s %s %s) (layer "%s"%s) %s (effects (font %s (size %s %s) (thickness %s) %s) %s))'%(C(['Hello','WWWW','ab_{cd}~{ef}','A\\nBgj','Mm@%','^{xx}W','——','漢字','Ω|','g']),f(U(5,35)),f(U(5,25)),C([0,90,45,f(U(0,360))]),C(['F.Cu','B.Cu']),kn,uu(),face,f(U(.6,2)),f(U(.6,2)),f(U(.1,.3)),C(['','bold','italic','bold italic']),j)
def rulearea():
    x,y=U(5,35),U(5,25); a=sorted(U(0,2*math.pi) for _ in range(4)); r=U(1,3)
    return '(zone (net 0) (net_name "") (layers %s) %s (hatch edge 0.5) (connect_pads (clearance 0)) (min_thickness 0.25) (keepout (tracks %s) (vias %s) (pads allowed) (copperpour allowed) (footprints allowed)) (fill (thermal_gap 0.5) (thermal_bridge_width 0.5)) (polygon (pts %s)))'%(C(['"F.Cu"','"*.Cu"','"F&B.Cu"','"In1.Cu"']),uu(),C(['allowed','not_allowed']),C(['allowed','not_allowed']),' '.join('(xy %s %s)'%(f(x+r*math.cos(t)),f(y+r*math.sin(t))) for t in a))

import pcbnew
bad=tot=0; st={}
for it in range(N):
    uid[0]=it*1000+1
    hdr='(kicad_pcb (version 20260206) (generator "pcbnew") (generator_version "10.0") (general (thickness 1.6)) (paper "A4") (layers (0 "F.Cu" signal) (4 "In1.Cu" signal) (6 "In2.Cu" signal) (2 "B.Cu" signal) (1 "F.Mask" user) (3 "B.Mask" user) (5 "F.SilkS" user) (25 "Edge.Cuts" user)) (setup (pad_to_mask_clearance 0))\n(gr_rect (start -50 -50) (end 90 80) (stroke (width 0.1) (type solid)) (fill no) (layer "Edge.Cuts"))'
    body=[]; pos=[]
    global_net='A'
    for i in range(random.randint(2,4)):
        x,y=8+i*9+U(-1,1),15+U(-4,4); side=C(['F.Cu','F.Cu','B.Cu']); ang=C([0,90,f(U(0,360))])
        p=pad('1',0,0,float(ang),U(0,360))
        import re
        p=re.sub(r'\(net "."\) ','',p); p=re.sub(r'\(padstack.*?\)\)\)','',p) if 0 else p
        if 'np_thru' in p or 'padstack' in p or 'remove_unused' in p or 'backdrill' in p: p='(pad "1" smd rect (at 0 0 0) (size 1 1) (layers "F.Cu") %s)'%uu()
        p=p[:-1]+' (net "A"))'
        body.append('(footprint "T:P%d" (layer "%s") %s (at %s %s %s) %s)'%(i,side,uu(),f(x),f(y),ang,p)); pos.append((x,y))
    for a,b in zip(pos,pos[1:]):
        d=lambda p:(p[0]+U(-1.6,1.6),p[1]+U(-1.6,1.6)) if R()<.5 else (p[0]+U(-.3,.3),p[1]+U(-.3,.3))
        s,e=d(a),d(b); w=U(.1,.5); l=C(['F.Cu','F.Cu','B.Cu','In1.Cu'])
        if R()<.5:
            m=((s[0]+e[0])/2+U(-.5,.5),(s[1]+e[1])/2+U(-.5,.5)); l2=C([l,'B.Cu'])
            body.append('(segment (start %s %s) (end %s %s) (width %s) (locked yes) (layer "%s") (net "A") %s)'%(*map(f,s),*map(f,m),f(w),l,uu()))
            o=(m[0]+U(-.4,.4),m[1]+U(-.4,.4)) if R()<.6 else m
            body.append('(via (at %s %s) (size 0.6) (drill 0.3) (layers "F.Cu" "B.Cu") (locked yes) (net "A") %s)'%(*map(f,m),uu()))
            body.append('(segment (start %s %s) (end %s %s) (width %s) (locked yes) (layer "%s") (net "A") %s)'%(*map(f,o),*map(f,e),f(w),l2,uu()))
        else: body.append('(segment (start %s %s) (end %s %s) (width %s) (locked yes) (layer "%s") (net "A") %s)'%(*map(f,s),*map(f,e),f(w),l,uu()))
    b='%s/t%d'%(W,it); open(b+'.kicad_pcb','w').write(hdr+'\n'.join(body)+')')
    r=subprocess.run(['./dump',b+'.kicad_pcb','/none',b+'.json'],capture_output=True,text=True)
    if r.returncode: st[r.stdout[:60]]=st.get(r.stdout[:60],0)+1; continue
    j=json.load(open(b+'.json'))
    if not j['count_ok'] or j['nets'][0]['use']: st['skip']=st.get('skip',0)+1; continue
    B=pcbnew.LoadBoard(b+'.kicad_pcb'); B.BuildConnectivity(); c=B.GetConnectivity()
    # clusters of pads
    pads=[p for F in B.Footprints() for p in F.Pads() if p.IsOnCopperLayer()]
    left={p.m_Uuid.AsString() for p in pads}; g=0
    byid={p.m_Uuid.AsString():p for p in pads}
    while left:
        k=left.pop(); g+=1; seen=set(); q=[byid[k]]
        while q:
            z=q.pop(); u=z.m_Uuid.AsString()
            if u in seen: continue
            seen.add(u); left.discard(u); q+=list(c.GetConnectedItems(z))
    tot+=1
    if g-1!=j['unrouted']: bad+=1; print('DIFF',it,'kicad',g-1,'cp',j['unrouted'])
print(tot,bad,st)
