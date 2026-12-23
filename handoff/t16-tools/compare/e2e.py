# usage: e2e.py seed n [locked frac]
import re,sys
src=open('/tmp/w4/geo2.py').read().split("def geom(")[0].replace("W='/tmp/w4/g%d'%seed","W='/tmp/w4/e%d'%seed")
exec(src)
for k in ('JAVA_TOOL_OPTIONS','_JAVA_OPTIONS','JDK_JAVA_OPTIONS'): os.environ.pop(k,None)
os.environ['ASAN_OPTIONS']='detect_leaks=0'
IGN={'track_dangling','via_dangling','silk_over_copper','annular_width','solder_mask_bridge','drill_out_of_range','track_width','via_diameter','padstack','starved_thermal','silk_overlap','missing_courtyard','isolated_copper','lib_footprint_issues','text_height','text_thickness'}
def drc(t):
    subprocess.run(['kicad-cli','pcb','drc','--refill-zones','--format','json','--units','mm','--severity-all','-o',t+'.drc.json',t+'.kicad_pcb'],capture_output=True)
    return json.load(open(t+'.drc.json'))
tot={}
for it in range(N):
    uid[0]=it*1000+1
    hdr='(kicad_pcb (version 20260206) (generator "pcbnew") (generator_version "10.0") (general (thickness 1.6)) (paper "A4") (layers (0 "F.Cu" signal) (4 "In1.Cu" signal) (6 "In2.Cu" %s) (2 "B.Cu" signal) (1 "F.Mask" user) (3 "B.Mask" user) (5 "F.SilkS" user) (25 "Edge.Cuts" user)) (setup (pad_to_mask_clearance 0))\n'%C(['signal','power'])
    body=edges()
    grid=[(x,y) for x in (6,13,20,27,34) for y in (6,12,18,24)]; random.shuffle(grid)
    for i,(px,py) in enumerate(grid[:12]):
        side=C(['F.Cu','F.Cu','B.Cu']); ang=C([0,90,f(U(0,360))])
        fp='(footprint "T:P%d" (layer "%s") %s (at %s %s %s) '%(i,side,uu(),f(px),f(py),ang)
        fp+=pad(1,-1.6,0,float(ang),U(0,360)); fp+=pad(2,1.6,0,float(ang),C([0,U(0,360)]))
        body.append(fp+')')
    if R()<.4: body.append(graphic())
    if R()<.4: body.append(rulearea())
    if R()<.5: body.append('(zone (net "A") (net_name "A") (layers "%s") %s (hatch edge 0.5) (connect_pads (clearance 0.2)) (min_thickness 0.2) (fill yes (thermal_gap 0.3) (thermal_bridge_width 0.3)) (polygon (pts (xy 3 3) (xy 37 3) (xy 37 27) (xy 3 27))))'%(C(LAY),uu()))
    for _ in range(random.randint(0,6)):
        x,y=U(5,35),U(5,25); lk=C(['(locked yes)','']); 
        body.append('(segment (start %s %s) (end %s %s) (width %s) %s (layer "%s") (net "%s") %s)'%(f(x),f(y),f(x+U(-3,3)),f(y+U(-3,3)),f(U(.1,.4)),lk,C(LAY),C(NETS),uu()))
        if R()<.4: body.append('(via (at %s %s) (size .6) (drill .3) (layers "F.Cu" "B.Cu") %s %s (net "%s") %s)'%(f(x),f(y),C(['','(remove_unused_layers yes) (keep_end_layers yes)','(remove_unused_layers yes) (keep_end_layers no)','(backdrill (size .8) (layers "B.Cu" "In2.Cu"))']),lk,C(NETS),uu()))
    classes=[{'name':'Default','clearance':.15,'track_width':.2,'via_diameter':.6,'via_drill':.3,'priority':2147483647},{'name':'X','priority':0,'clearance':.25,'track_width':.3,'via_diameter':.7,'via_drill':.35},{'name':'Y','priority':1,'clearance':.12,'track_width':.15,'via_diameter':.5,'via_drill':.25}]
    pro={'board':{'design_settings':{'rules':{'min_clearance':0,'min_track_width':.05,'min_via_annular_width':.05,'min_via_diameter':.2,'min_through_hole_diameter':.1,'min_hole_clearance':C([.1,.25]),'min_hole_to_hole':C([.25,.25,.5]),'min_copper_edge_clearance':0 if any('np_thru' in b and 'oval' in b for b in body) else .3}}},'meta':{'filename':'t.kicad_pro','version':3},'net_settings':{'classes':classes,'meta':{'version':5},'netclass_assignments':None,'netclass_patterns':[{'pattern':'B','netclass':'X'},{'pattern':'C','netclass':'Y'}]}}
    b=W+'/t%d'%it
    json.dump(pro,open(b+'.kicad_pro','w')); open(b+'.kicad_pcb','w').write(hdr+'\n'.join(body)+'\n)')
    os.makedirs(b+'_d',exist_ok=True)
    r=subprocess.run(['/tmp/w4/route',b+'.kicad_pcb',b+'.kicad_pro',b+'.json','0','64',b+'_d','25000'],capture_output=True,text=True)
    print(it,r.stdout.strip()[:260],r.stderr[:300],flush=True)
    if r.returncode: continue
    j=json.load(open(b+'.json'))
    subprocess.run(['/tmp/w4/dump',b+'.kicad_pcb',b+'.kicad_pro',b+'.job.json']); nm=[n['name'] for n in json.load(open(b+'.job.json'))['nets']]
    if j['outcome']==1: continue
    out=[];ti=vi=0
    for l in body:
        if l.startswith('(segment'): ti+=1; ok=j['kt'][ti-1]
        elif l.startswith('(via'): vi+=1; ok=j['kv'][vi-1]
        else: ok=1
        if ok: out.append(l)
    ids=set()
    for k,w in enumerate(j['w']):
        u='%08x-1111-4000-8000-000000000000'%k; ids.add(u)
        out.append('(segment (start %s %s) (end %s %s) (width %s) (layer "%s") (net "%s") (uuid "%s"))'%(*[f(z/1e6) for z in w[3:7]],f(w[2]/1e6),LAY[w[1]],nm[w[0]],u))
    for k,w in enumerate(j['v']):
        u='%08x-2222-4000-8000-000000000000'%k; ids.add(u)
        out.append('(via (at %s %s) (size %s) (drill %s) (layers "F.Cu" "B.Cu") (net "%s") (uuid "%s"))'%(f(w[3]/1e6),f(w[4]/1e6),f(w[1]/1e6),f(w[2]/1e6),nm[w[0]],u))
    t=W+'/r%d'%it; json.dump(pro,open(t+'.kicad_pro','w')); open(t+'.kicad_pcb','w').write(hdr+'\n'.join(out)+'\n)')
    d=drc(t); op=sum(j['open'])
    routed=[n for n,x in zip(nm,json.load(open(b+'.job.json'))['nets']) if x['use']==0]
    un=[v for v in d['unconnected_items'] if any('[%s]'%n in v['items'][0]['description'] for n in routed if n)]
    print('   open cp',op,'kicad (routed nets)',len(un))
    for v in d['violations']:
        if v['type'] in IGN or not any(x['uuid'] in ids for x in v['items']): continue
        print('   !!',v['type'],v['description'][:130],[x['description'] for x in v['items']])
