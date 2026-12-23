import random, json, os, subprocess, sys, math
from shapely.geometry import Point, LineString, Polygon, MultiPolygon
from shapely.ops import unary_union
seed=int(sys.argv[1]); N=int(sys.argv[2]); random.seed(seed)
W='/tmp/w4/g%d'%seed; os.makedirs(W,exist_ok=True)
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
def geom(p,w,fl):
    p=[(x/1e6,y/1e6) for x,y in p]
    if fl: 
        g=Polygon(p); return g if g.is_valid else g.buffer(0).union(LineString(p+p[:1]))
    if len(p)==1 or p[0]==p[1]: return Point(p[0]).buffer(w/2e6,64)
    return LineString(p).buffer(w/2e6,64)
stats={}
for it in range(N):
    uid[0]=it*1000+1
    hdr='(kicad_pcb (version 20260206) (generator "pcbnew") (generator_version "10.0") (general (thickness 1.6)) (paper "A4") (layers (0 "F.Cu" signal) (4 "In1.Cu" signal) (6 "In2.Cu" signal) (2 "B.Cu" signal) (1 "F.Mask" user) (3 "B.Mask" user) (5 "F.SilkS" user) (25 "Edge.Cuts" user)) (setup (pad_to_mask_clearance 0))\n'
    body=edges()
    for i in range(random.randint(4,8)):
        ang=C([0,90,180,270,f(U(0,360))]); side=C(['F.Cu','F.Cu','B.Cu'])
        px,py=U(3,37),U(3,27)
        fp='(footprint "T:P%d" (layer "%s") %s (at %s %s %s) '%(i,side,uu(),f(px),f(py),ang)
        if R()<.2: fp+='(clearance %s) '%f(U(0,.8))
        if R()<.2: fp+='(zone_connect %d) '%C([0,1,2])
        for k in range(random.randint(1,3)): fp+=pad(k+1,U(-3,3),U(-3,3),float(ang),C([float(ang),float(ang)+90,U(0,360)]))+'\n'
        if R()<.2: fp+='(fp_line (start %s %s) (end %s %s) (stroke (width 0.2) (type solid)) (layer "F.Cu") %s)'%(f(U(-3,3)),f(U(-3,3)),f(U(-3,3)),f(U(-3,3)),uu())
        body.append(fp+')')
    for _ in range(random.randint(0,3)): body.append(graphic())
    for _ in range(random.randint(0,1)): body.append(text())
    for _ in range(random.randint(0,1)): body.append(rulearea())
    for _ in range(random.randint(1,4)):
        x,y=U(3,37),U(3,27)
        lk=C(['(locked yes)','(locked yes)','']); n='(net "%s")'%C(NETS) if R()<.9 else ''
        body.append(C(['(segment (start %s %s) (end %s %s) (width %s) %s (layer "%s") %s %s)'%(f(x),f(y),f(x+U(-3,3)),f(y+U(-3,3)),f(U(.1,.6)),lk,C(LAY),n,uu()),'(arc (start %s) (mid %s) (end %s) (width %s) %s (layer "%s") %s %s)'%(*arc3(x,y,2.5),f(U(.1,.6)),lk,C(LAY),n,uu())]))
    for _ in range(random.randint(0,3)):
        d=U(.2,.6); sz=d+U(.0,.5); ty,ly=C([('','"F.Cu" "B.Cu"')]*3+[('blind','"F.Cu" "In1.Cu"'),('buried','"In1.Cu" "In2.Cu"'),('micro','"F.Cu" "In1.Cu"')])
        ex=''
        if not ty and R()<.3: ex=C(['(remove_unused_layers yes) (keep_end_layers yes)','(remove_unused_layers yes) (keep_end_layers no)','(backdrill (size %s) (layers "B.Cu" "In2.Cu"))'%f(d+.4),'(padstack (mode front_inner_back) (layer "Inner" (size %s)) (layer "B.Cu" (size %s)))'%(f(d+U(.05,.6)),f(d+U(.05,.6)))])
        body.append('(via %s (at %s %s) (size %s) (drill %s) (layers %s) (locked yes) %s %s %s)'%(ty,f(U(3,37)),f(U(3,27)),f(sz),f(d),ly,ex,'(net "%s")'%C(NETS),uu()))
    names=['X','Y']
    classes=[{'name':'Default','clearance':round(U(.1,.3),4),'track_width':.2,'via_diameter':.6,'via_drill':.3,'priority':2147483647}]+[{'name':n,'priority':i,'clearance':round(U(.05,.8),4),'track_width':round(U(.1,.4),4),'via_diameter':round(U(.4,.9),4),'via_drill':round(U(.2,.5),4)} for i,n in enumerate(names)]
    pro={'board':{'design_settings':{'rules':{'min_clearance':0,'min_track_width':.05,'min_via_annular_width':C([0,.05,.1]),'min_via_diameter':.2,'min_through_hole_diameter':.1,'min_hole_clearance':C([0,.25,.6]),'min_hole_to_hole':0,'min_copper_edge_clearance':C([0,.3,.5,1]) if not any('np_thru' in b and 'oval' in b for b in body) else 0}}},'meta':{'filename':'t.kicad_pro','version':3},'net_settings':{'classes':classes,'meta':{'version':5},'netclass_assignments':None,'netclass_patterns':[{'pattern':'B','netclass':'X'},{'pattern':'C','netclass':'Y'},{'pattern':'D','netclass':'X'}]}}
    base=W+'/t%d'%it
    json.dump(pro,open(base+'.kicad_pro','w'))
    open(base+'.kicad_pcb','w').write(hdr+'\n'.join(body)+'\n)')
    r=subprocess.run(['/tmp/w4/dump_san',base+'.kicad_pcb',base+'.kicad_pro',base+'.json'],capture_output=True,text=True,env=dict(os.environ,ASAN_OPTIONS='detect_leaks=0'))
    if r.returncode not in(0,2,3,4): print('CRASH',it,r.stdout,r.stderr[:800]); continue
    key=r.stdout.strip()[:70]; stats[key]=stats.get(key,0)+1
    if r.returncode: continue
    j=json.load(open(base+'.json'))
    if not j['count_ok']: stats['count '+j['count_reason']]=stats.get('count '+j['count_reason'],0)+1
    nets=j['nets']; obs=[]
    for p in j['pads']:
        cl=max(p['clr'],nets[p['net']]['clr'] if p['net']>=0 else j['default_clr'])
        for c in p['copper']: obs.append((geom(c['p'],c['w'],c['f']),c['l'],p['net'],cl,'pad'))
    for w in j['wires']: 
        if w['lock']: obs.append((geom(w['p'],w['w'],0),1<<w['l'],w['net'],nets[w['net']]['clr'],'wire'))
    for v in j['vias']: 
        if v['lock']: obs.append((geom([v['p']],v['size'],0),v['l'],v['net'],nets[v['net']]['clr'],'via'))
    areas=[(geom(a['p'],a['w'],a['f']),a['l'],a['t'],a['v'],a['clr']) for a in j['areas']]
    outer=None;holes=[]
    for c in j['contours']:
        g=Polygon([(x/1e6,y/1e6) for x,y in c['p']])
        if c['hole']: holes.append(g)
        else: outer=g
    if not outer.is_valid: stats['badoutline']=stats.get('badoutline',0)+1; continue
    routed=[i for i,n in enumerate(nets) if n['use']==0]
    if not routed: stats['noroute']=stats.get('noroute',0)+1; continue
    line=outer.exterior
    placed=[]
    def slack(g,net,ls,via):
        n=nets[net]; m=1e9
        if not outer.contains(g): return -1
        m=line.distance(g)-j['edge']/1e6
        for h in holes: m=min(m,h.distance(g)-j['edge']/1e6)
        for (o,l,on,cl,_) in obs:
            if l&ls and on!=net: m=min(m,o.distance(g)-max(cl,n['clr'])/1e6)
        for (o,l,t,v,cl) in areas:
            if l&ls and (v if via else t): m=min(m,o.distance(g)-max(cl,n['clr'])/1e6)
        for (o,l,on,cl) in placed:
            if l&ls and on!=net: m=min(m,o.distance(g)-max(cl,n['clr'],650000 if via else 0)/1e6-.01)
        return m
    ti=vi=0; body2=[]
    for b in body:
        if b.startswith('(segment') or b.startswith('(arc'):
            if j['kept_tracks'][ti]: body2.append(b)
            ti+=1
        elif b.startswith('(via'):
            if j['kept_vias'][vi]: body2.append(b)
            vi+=1
        else: body2.append(b)
    assert ti==len(j['kept_tracks'])
    new=[];cnt=0;ids={}
    for tr in range(3000):
        if cnt>=60: break
        net=C(routed); n=nets[net]
        x,y=U(.3,39.7),U(.3,29.7)
        if R()<.75:
            l=random.randrange(4); a=U(0,2*math.pi); L=C([.05,.3,1,3])
            e=(round(x+L*math.cos(a),6),round(y+L*math.sin(a),6)); s=(round(x,6),round(y,6))
            m=slack(LineString([s,e]),net,1<<l,False)
            w=2*m-.0008
            if w>1.5: w=round(U(n['width']/1e6,1.5),6)
            if w<n['width']/1e6 or w>3: continue
            cnt+=1; u='%08x-1111-4000-8000-000000000000'%cnt; ids[u]=(net,l,w); placed.append((LineString([s,e]).buffer(w/2),1<<l,net,n['clr']))
            new.append('(segment (start %s %s) (end %s %s) (width %s) (layer "%s") (net "%s") (uuid "%s"))'%(f(s[0]),f(s[1]),f(e[0]),f(e[1]),f(w),LAY[l],n['name'],u))
        else:
            m=slack(Point(x,y),net,15,True); sz=2*m-.0008
            if sz>1.5: sz=max(n['via']/1e6,1.2)
            if sz<n['via']/1e6 or sz>3: continue
            ring=(n['via']-n['drill'])/2e6
            cnt+=1; u='%08x-1111-4000-8000-000000000000'%cnt; ids[u]=(net,'via',sz); placed.append((Point(x,y).buffer(sz/2),15,net,max(n['clr'],650000)))
            new.append('(via (at %s %s) (size %s) (drill %s) (layers "F.Cu" "B.Cu") (net "%s") (uuid "%s"))'%(f(round(x,6)),f(round(y,6)),f(sz),f(sz-2*ring),n['name'],u))
    if not new: continue
    t=W+'/r%d'%it
    json.dump(pro,open(t+'.kicad_pro','w'))
    open(t+'.kicad_pcb','w').write(hdr+'\n'.join(body2)+'\n'+'\n'.join(new)+'\n)')
    r=subprocess.run(['kicad-cli','pcb','drc','--format','json','--units','mm','--severity-all','-o',t+'.drc.json',t+'.kicad_pcb'],capture_output=True,text=True)
    if not os.path.exists(t+'.drc.json'): print('NODRC',it,r.stdout[-200:],r.stderr[-200:]); continue
    d=json.load(open(t+'.drc.json')); stats['tested']=stats.get('tested',0)+cnt
    seen=0
    for v in d['violations']:
        it_=[x['uuid'] for x in v['items']]
        nw=[u for u in it_ if u in ids]
        if not nw or (len(it_)>1 and len(nw)==len(it_)) : continue
        if v['type'] in('track_dangling','via_dangling','unconnected_items','silk_over_copper','annular_width','hole_to_hole','holes_co_located','solder_mask_bridge','drill_out_of_range','track_width','via_diameter','padstack','starved_thermal','hole_near_hole','drilled_holes_too_close','drilled_holes_colocated','silk_overlap','missing_courtyard','isolated_copper','track_not_centered_on_via','items_not_allowed','lib_footprint_issues'):
            if v['type']!='items_not_allowed': continue
        if 'Curve on Edge' in str(v['items']): stats['curve']=stats.get('curve',0)+1; continue
        k='V '+v['type']; stats[k]=stats.get(k,0)+1
        # KiCad changed the net of an original item by its connections
        bad=False
        for x in v['items']:
            if x['uuid'] in ids: continue
            line=[l for l in hdr.split('\n')+'\n'.join(body2).split('\n') if x['uuid'] in l]
            import re
            q=re.search(r'\[(\w)\]',x['description'])
            if line and q and '(net "%s")'%q.group(1) not in line[0]: bad=True
        if bad: stats['netchange']=stats.get('netchange',0)+1; continue
        seen+=1
        if seen<=4: print(it,v['type'],v['description'][:120],[ (x['description'][:60],x['uuid'][:8]) for x in v['items']],ids[nw[0]])
print(stats)
