from lib import *
import random,sys
seed=int(sys.argv[1]);N=int(sys.argv[2]);exe=sys.argv[3] if len(sys.argv)>3 else '/tmp/w5/n/tool'
random.seed(seed)
for it in range(N):
    h=random.choice([.25,.25,.5,.7]); nets=['A','B','C','D','E','F','G','H']; b=rect(0,0,30,22)
    for r in range(5):
        for c in range(8):
            x=3+c*3.3+random.uniform(-.6,.6); y=3+r*3.9+random.uniform(-.6,.6); k=random.random(); n=random.choice(nets)
            if k<.55: d=random.choice([.6,.8,1.0]); s=d+random.choice([.2,.3,.6]); b+=fp(f'{x:.4f}',f'{y:.4f}',f'(pad "1" thru_hole circle (at 0 0) (size {s} {s}) (drill {d}) (layers "*.Cu" "*.Mask") (net "{n}"))')
            elif k<.65: b+=fp(f'{x:.4f}',f'{y:.4f}','(pad "" np_thru_hole circle (at 0 0) (size 1 1) (drill 1) (layers "*.Cu" "*.Mask"))')
            else: b+=fp(f'{x:.4f}',f'{y:.4f}',f'(pad "1" smd rect (at 0 0) (size 1 .6) (layers "{random.choice(["F.Cu","B.Cu"])}") (net "{n}"))')
    for _ in range(4): b+=f'(via (at {random.uniform(2,28):.4f} {random.uniform(2,20):.4f}) (size 0.6) (drill 0.3) (locked yes) (layers "F.Cu" "B.Cu") (net "{random.choice(nets)}"))'
    p=write(f'th{seed}_{it}',b,pro({"min_hole_to_hole":h,"min_hole_clearance":0.25,"min_via_annular_width":.05}))
    o,r=route('',p,pr=False,exe=exe,to=30000)
    l=[x for x in r.split('\n') if 'outcome' in x]; print(it,h,(l or [r])[0][:150])
    if o:
        d=drc(o); d0=drc(p,False); a={json.dumps([sorted(str(i['pos']) for i in v['items']),v['type']]) for v in d0['violations']}
        d['violations']=[v for v in d['violations'] if v['type']!='annular_width' and json.dumps([sorted(str(i['pos']) for i in v['items']),v['type']]) not in a]; show(d)
