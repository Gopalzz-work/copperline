import subprocess,json,os,collections,sys
env={k:v for k,v in os.environ.items() if k not in('JAVA_TOOL_OPTIONS','_JAVA_OPTIONS','JDK_JAVA_OPTIONS')}
L2='(0 "F.Cu" signal) (2 "B.Cu" signal)'
L4='(0 "F.Cu" signal) (4 "In1.Cu" signal) (6 "In2.Cu" signal) (2 "B.Cu" signal)'
HEAD='(kicad_pcb (version 20260206) (generator "pcbnew") (generator_version "10.0") (general (thickness 1.6)) (paper "A4") (layers %s (13 "F.Paste" user) (15 "B.Paste" user) (1 "F.Mask" user) (3 "B.Mask" user) (5 "F.SilkS" user) (7 "B.SilkS" user) (25 "Edge.Cuts" user) (31 "F.CrtYd" user) (29 "B.CrtYd" user) (35 "F.Fab" user) (33 "B.Fab" user))\n'
def rect(x,y,X,Y): return f'(gr_rect (start {x} {y}) (end {X} {Y}) (stroke (width 0.1) (type solid)) (fill no) (layer "Edge.Cuts"))\n'
_n=[0]
def fp(x,y,body,ang=0,layer='F.Cu',extra=''):
    _n[0]+=1
    return f'(footprint "T:P" (layer "{layer}") (at {x} {y} {ang}) (property "Reference" "U{_n[0]}" (at 0 0 0) (layer "F.Fab") (effects (font (size 1 1) (thickness 0.1)))) {extra} {body})\n'
def pro(rules={},cls=[],pats=[],default={}):
    d=dict(name="Default",clearance=0.2,track_width=0.2,via_diameter=0.6,via_drill=0.3,microvia_diameter=0.3,microvia_drill=0.1,diff_pair_width=0.2,diff_pair_gap=0.25,priority=2147483647); d.update(default)
    return json.dumps({"board":{"design_settings":{"rules":rules}},"net_settings":{"classes":[d]+cls,"meta":{"version":5},"netclass_patterns":pats,"netclass_assignments":None},"meta":{"version":3}})
def write(name,body,project=None,layers=L2):
    p=f'/tmp/w5/n/t/{name}.kicad_pcb'; open(p,'w').write(HEAD%layers+body+')\n'); open(p[:-3]+'pro','w').write(project or pro()); return p
def tool(mode,p,out='/tmp/w5/n/t/out.txt',ex={},exe='/tmp/w5/n/tool',to=60000):
    e=dict(env); e.update(ex); r=subprocess.run([exe,mode,p,p[:-3]+'pro',out,str(to)],capture_output=True,text=True,env=e); return r.stdout+r.stderr
def drc(p,refill=True):
    j=p[:-9]+'json'; r=subprocess.run(['kicad-cli','pcb','drc','--severity-all','--format','json']+(['--refill-zones'] if refill else [])+['-o',j,p],capture_output=True,text=True)
    try: return json.load(open(j))
    except Exception: return {'violations':[],'unconnected_items':[],'err':r.stdout+r.stderr}
SKIP={'lib_footprint_issues','lib_footprint_mismatch','silk_overlap','silk_over_copper','courtyards_overlap','missing_courtyard','malformed_courtyard','silk_edge_clearance','text_height','text_thickness','footprint_type_mismatch','footprint_symbol_mismatch','missing_footprint','extra_footprint','net_conflict','track_dangling','via_dangling','duplicate_footprints','solder_mask_bridge'}
def show(d,full=True):
    if 'err' in d: print('DRCERR',d['err'][:300])
    vs=[v for v in d['violations'] if v['type'] not in SKIP]
    print('  DRC',dict(collections.Counter(v['type'] for v in vs)),'unconnected',len(d['unconnected_items']))
    if full:
        for v in vs[:6]: print('    ',v['type'],v['description'],'|',[i['description']+str(i['pos']) for i in v['items']])
def route(name,p,ex={},pr=True,exe='/tmp/w5/n/tool',to=60000):
    o=p[:-10]+'_r.kicad_pcb'
    if os.path.exists(o): os.remove(o)
    r=tool('route',p,o,ex,exe,to)
    if pr: print(name,r)
    if os.path.exists(o): open(o[:-3]+'pro','w').write(open(p[:-3]+'pro').read()); return o,r
    return None,r
