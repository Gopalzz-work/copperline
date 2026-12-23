import json,random,sys,shutil,os
from r import check
D='/root/kisrc/demos/cm5_minima/CM5_MINIMA_3'
import pcbnew
nets=[str(n) for n in pcbnew.LoadBoard(D+'.kicad_pcb').GetNetsByName().keys() if str(n)]
base=json.load(open(D+'.kicad_pro'))
os.makedirs('rp',exist_ok=True)
for seed in range(int(sys.argv[1]),int(sys.argv[2])):
    random.seed(seed); p=json.loads(json.dumps(base)); ns=p['net_settings']
    v=random.choice([3,4,5,5]); ns['meta']['version']=v
    names=['A','B','C','b','Ä','Default','']; cs=[]
    for n in random.sample(names,random.randint(0,7)) :
        c={'name':n}
        if random.random()<.8:c['priority']=random.randint(-1,3) if n!='Default' else 2147483647 if v>3 else 1
        for k,lo,hi in(('clearance',0,.6),('track_width',.05,.8),('via_diameter',.3,1.2),('via_drill',.1,.6)):
            r=random.random()
            if r<.6 or n=='Default': c[k]=round(random.uniform(lo,hi),random.choice([1,3,6,9]))
            elif r<.7: c[k]=None
            elif r<.75: c[k]='0.3'
        cs.append(c)
    ns['classes']=cs
    names.append('Unknown')
    a={random.choice(nets):random.choice(names) if v<4 else random.sample(names,random.randint(0,3)) for _ in range(random.randint(0,40))}
    ns['netclass_assignments']=random.choice([a,a,None])
    ps=[]
    for _ in range(random.randint(0,8)):
        n=random.choice(nets); i=random.randint(0,len(n)); 
        q=random.choice([n[:i]+'*','*'+n[i:],n,n[:i]+'?'+n[i+1:],n[:i]+'.*',n[:3]+'.+'])
        ps.append({'netclass':random.choice(names),'pattern':q})
    ns['netclass_patterns']=ps
    R=p['board']['design_settings']['rules']
    for k in('min_clearance','min_track_width','min_via_annular_width','min_via_diameter','min_through_hole_diameter','min_hole_to_hole','min_hole_clearance','min_copper_edge_clearance'):
        r=random.random()
        if r<.2: R.pop(k,None)
        elif r<.3: R[k]=random.choice([-1,-0.01,-0.005,30,150,1e9,None,'x',0])
        elif r<.7: R[k]=round(random.uniform(0,.5),random.choice([2,6]))
    shutil.copy(D+'.kicad_pcb','rp/t%d.kicad_pcb'%seed)
    json.dump(p,open('rp/t%d.kicad_pro'%seed,'w'),indent=2)
    check('rp/t%d.kicad_pcb'%seed,'rp/t%d.kicad_pro'%seed)
    os.remove('rp/t%d.kicad_pcb'%seed)
