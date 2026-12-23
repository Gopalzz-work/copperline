from lib import *
import random,pcbnew,re,math
seed=int(sys.argv[1]);R=random.Random(seed)
ap=['A','a','GND','VCC','/','_','-','+','.','3V3','D','{slash}','DP','DN','[0]','1','2','(','~{RST}','^{x}','µ','é','net','Bus','{D0}','|','$',' ','\\\\','"'] 
def nm(k=None): return ''.join(R.choice(ap[:26]) for _ in range(k or R.randint(1,4)))
def pat():
    r=R.random()
    if r<.3: n=R.choice(nets); 
    else: n=nm()
    out=''
    for ch in n:
        x=R.random()
        if x<.12: out+='*'
        elif x<.18: out+='?'
        elif x<.22: out+='.*'
        elif x<.25: out+='['+ch+'x]' if ch not in '\\[]^' else ch
        elif x<.27: out+=ch+'+'
        elif x<.29: out+='('+ch+'|z)' if ch not in '()|*+?[{' else ch
        elif x<.30: out+='\\'+ch
        elif x<.31: out+='\\d'
        else: out+=ch
    if R.random()<.1: out='^'+out
    if R.random()<.1: out+='$'
    return out
diffs=0;ref=0;cmpd=0
for it in range(int(sys.argv[2])):
    nets=list({nm() for _ in range(60)})
    cl=[]
    names=[]
    for i in range(R.randint(1,6)):
        n=R.choice(['P','Q','Zed','abc','HV','x']) + str(i); names.append(n)
        c=dict(name=n,priority=R.choice([0,0,1,2,3,-1,5]))
        for k,a,b in(('clearance',.05,1),('track_width',.05,2),('via_diameter',.3,2),('via_drill',.1,1)):
            if R.random()<.7: c[k]=round(R.uniform(a,b),4)
        cl.append(c)
    P=[dict(netclass=R.choice(names+['Default','nope']),pattern=pat()) for _ in range(R.randint(0,2))]
    j=json.loads(pro(rules={k:v for k,v in {"min_clearance":R.choice([0,.1,.3]),"min_track_width":R.choice([0,.2,.5,99]),"min_via_annular_width":R.choice([.05,.2,-1]),"min_via_diameter":R.choice([.2,.5,30]),"min_through_hole_diameter":R.choice([.2,.3,.6]),"min_hole_clearance":.25,"min_copper_edge_clearance":R.choice([0,.5,-0.01,26])}.items() if R.random()<.8},cls=cl,pats=P))
    A={}
    for n in R.sample(nets,8): A[n]=R.sample(names+['Default','ghost'],R.randint(1,2))
    j['net_settings']['netclass_assignments']=A if R.random()<.7 else None
    esc=lambda s:s.replace('\\','\\\\').replace('"','\\"')
    b=rect(0,0,200,200)+''.join(f'(segment (start {i} 1) (end {i} 2) (width 0.2) (layer "F.Cu") (net "{esc(n)}"))\n' for i,n in enumerate(nets))
    p=write(f'nc/{seed}_{it}',b,json.dumps(j))
    r=tool('job',p,ex={'V':'1'})
    if 'REFUSED' in r:
        ref+=1; m=re.search('REFUSED.*',r).group(0); 
        if 'unsupported_net_pattern' not in m: print(it,m)
        continue
    bd=pcbnew.LoadBoard(p); ds=bd.GetDesignSettings(); ns=ds.m_NetSettings
    got={}
    for m in re.finditer(r"net \d+ '(.*)' use (\d+) w (-?\d+) c (-?\d+) via (-?\d+) drill (-?\d+)",r): got[m[1]]=tuple(int(m[i]) for i in(2,3,4,5,6))
    for n in nets:
        if n not in got: print('missing',n); continue
        nc=ns.GetEffectiveNetClass(n); u,w,c,v,d=got[n]
        W=max(nc.GetTrackWidth(),ds.m_TrackMinWidth);C=max(nc.GetClearance(),ds.m_MinClearance);D=max(nc.GetViaDrill(),ds.m_MinThroughDrill);V=max(nc.GetViaDiameter(),ds.m_ViasMinSize,D+2*ds.m_ViasMinAnnularWidth)
        C=max(C,math.floor(ds.m_HoleClearance-(V-D)/2+.5))
        cmpd+=1
        if (w,c,v,d)!=(W,C,V,D):
            diffs+=1
            if diffs<6: print(it,repr(n),'got',(w,c,v,d),'kicad',(W,C,V,D),nc.GetName(),'P',P,'A',A.get(n) if j['net_settings']['netclass_assignments'] else None)
print('seed',seed,'compared',cmpd,'diffs',diffs,'refused',ref)
