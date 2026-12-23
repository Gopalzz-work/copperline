import subprocess,os,json,shutil,sys
S='/path/to/work'
R='/home/user/copperline'; W=S+'/k'
sys.path.insert(0,W)
from show import show
def header(layers=2,setup='',thick='1.6'):
    inner=''.join('(%d "In%d.Cu" signal)'%(4+2*i,i+1) for i in range(layers-2))
    return '''(kicad_pcb (version 20260206) (generator "pcbnew") (generator_version "10.0")
(general (thickness %s) (legacy_teardrops no)) (paper "A4")
(layers (0 "F.Cu" signal)%s(2 "B.Cu" signal)(13 "F.Paste" user)(15 "B.Paste" user)(5 "F.SilkS" user "F.Silkscreen")(7 "B.SilkS" user "B.Silkscreen")(1 "F.Mask" user)(3 "B.Mask" user)(25 "Edge.Cuts" user)(27 "Margin" user)(31 "F.CrtYd" user "F.Courtyard")(29 "B.CrtYd" user "B.Courtyard")(35 "F.Fab" user)(33 "B.Fab" user))
(setup %s)
'''%(thick,inner,setup)
n=[0]
def uid():
    n[0]+=1; return '(uuid "72000000-0000-4000-8000-%012d")'%n[0]
def pad(num,typ,shape,at,size,net=None,layers=None,extra=''):
    layers=layers or ('"F.Cu" "F.Mask" "F.Paste"' if typ=='smd' else '"*.Cu" "*.Mask"')
    return '(pad "%s" %s %s (at %s) (size %s) %s (layers %s) %s %s)'%(num,typ,shape,at,size,extra if extra.startswith('(drill') else '',layers,('(net "%s")'%net if net else ''),(extra if not extra.startswith('(drill') else '')+uid())
def fp(ref,at,pads,name='t:FP',layer='F.Cu',attr='smd',value='V',extra=''):
    side='F' if layer=='F.Cu' else 'B'
    if side=='B': pads=[p.replace('"F.','"B.') for p in pads]
    return '''(footprint "%s" (layer "%s") %s (at %s) (property "Reference" "%s" (at 0 -3 0) (layer "%s.SilkS") (hide yes) %s (effects (font (size 1 1) (thickness 0.15))))
(property "Value" "%s" (at 0 3 0) (layer "%s.Fab") %s (effects (font (size 1 1) (thickness 0.15)))) %s %s %s)
'''%(name,layer,uid(),at,ref,side,uid(),value,side,uid(),'(attr %s)'%attr if attr else '',extra,'\n'.join(pads))
def edge(x0=0,y0=0,x1=60,y1=40):
    return '(gr_rect (start %s %s) (end %s %s) (stroke (width 0.05) (type default)) (fill no) (layer "Edge.Cuts") %s)\n'%(x0,y0,x1,y1,uid())
def seg(a,b,net,w=0.25,layer='F.Cu'):
    return '(segment (start %s) (end %s) (width %s) (layer "%s") (net "%s") %s)\n'%(a,b,w,layer,net,uid())
def via(at,net,size=0.8,drill=0.4,layers='"F.Cu" "B.Cu"',typ='',extra=''):
    return '(via %s (at %s) (size %s) (drill %s) (layers %s) %s (net "%s") %s)\n'%(typ,at,size,drill,layers,extra,net,uid())
def run(cmd,env=None):
    r=subprocess.run(cmd,capture_output=True,text=True,env=env,timeout=100); return r
def kicad(home,*a):
    os.makedirs(home,exist_ok=True)
    e=dict(os.environ,HOME=home,KICAD_CONFIG_HOME=home,TMPDIR=home,XDG_CONFIG_HOME=home)
    r=run(['kicad-cli',*a],e)
    return r
def export(b,out,drill=False,ger=(),refill=False,layers=2):
    shutil.rmtree(out,ignore_errors=True); os.makedirs(out); home=out+'.home'
    n=os.path.basename(b)[:-10]; o1=['--use-drill-file-origin'] if drill else []; o2=['--drill-origin','plot'] if drill else []
    L=','.join(['F.Cu']+['In%d.Cu'%(i+1) for i in range(layers-2)]+['B.Cu','F.Paste','B.Paste','F.Silkscreen','B.Silkscreen','F.Mask','B.Mask','Edge.Cuts'])
    rs=[kicad(home,'pcb','export','gerbers','-l',L,*o1,*ger,'-o',out+'/',b),
    kicad(home,'pcb','export','drill','--excellon-separate-th',*o2,'-o',out+'/',b),
    kicad(home,'pcb','export','pos','--format','csv','--units','mm','--exclude-dnp',*o1,'-o',out+'/'+n+'-pos.csv',b),
    kicad(home,'pcb','export','ipcd356','-o',out+'/'+n+'.d356',b)]
    for r in rs:
        if r.returncode: print('KICAD',r.args[1:4],r.stdout[-300:],r.stderr[-300:])
def check(pkg,b=None,cli='b',prof=R+'/profiles/fab-jlcpcb.json',extra=()):
    r=run([S+'/'+cli+'/copperline','check','package',pkg,'--profile',prof]+(['--board',b] if b else [])+list(extra))
    if r.stderr: print('STDERR',r.stderr[:1500])
    try: return json.loads(r.stdout)
    except Exception: print('NOJSON',r.returncode,r.stdout[:300]); return {}
def make(name,body,layers=2,setup='',fill=False,thick='1.6',norm=True,**k):
    d=W+'/x/'+name; os.makedirs(d,exist_ok=True); b=d+'/'+name+'.kicad_pcb'
    open(b,'w').write(header(layers,setup,thick)+body+')\n')
    if norm:
        r=kicad(d+'/home','pcb','upgrade','--force',b)
        if r.returncode: print(name,'UPGRADE',r.stdout,r.stderr)
    if fill:
        r=kicad(d+'/home','pcb','drc','--refill-zones','--save-board','-o',d+'/drc.txt',b)
        if r.returncode: print(name,'DRC',r.stdout,r.stderr)
    export(b,d+'/p',layers=layers,**k)
    return b,d+'/p'
def go(name,body,cli='san',**k):
    b,p=make(name,body,**k); d=check(p,b,cli); print('==',name); print(show(d)); return b,p,d
