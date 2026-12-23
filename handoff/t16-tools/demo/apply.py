# apply tracks.txt to a copy of a board; fill; DRC before and after
import sys,os,json,subprocess,shutil,collections,pcbnew
f,tr,out=sys.argv[1:4]
def drc(p):
    j=p[:-9]+'json'; subprocess.run(['kicad-cli','pcb','drc','--severity-all','--format','json','--units','mm','-o',j,p],capture_output=True); return json.load(open(j))
os.makedirs(out,exist_ok=True)
for q in(out+'/a.kicad_pcb',out+'/b.kicad_pcb'): shutil.copy(f,q); 
for x in 'ab': shutil.copy(f[:-3]+'pro',out+'/'+x+'.kicad_pro'); 
if os.path.exists(f[:-3]+'dru'):
    for x in 'ab': shutil.copy(f[:-3]+'dru',out+'/'+x+'.kicad_dru')
kept={l.split()[1] for l in open(tr) if l[0]=='K'}
b=pcbnew.LoadBoard(out+'/b.kicad_pcb'); cu=list(b.GetEnabledLayers().CuStack())
for t in list(b.GetTracks()):
    if t.m_Uuid.AsString() not in kept: b.Delete(t)
names={}; use={}; op=0
for l in open(tr):
    t=l.rstrip('\n').split('\t')
    if t[0]=='K': continue
    if t[0]=='N': names[t[1]]=t[2]; use[t[2]]=int(t[3]); op+=int(t[4]) if t[3]=='0' else 0
    elif t[0]=='W':
        w=pcbnew.PCB_TRACK(b); w.SetWidth(int(t[2])); w.SetLayer(cu[int(t[3])]); w.SetStart(pcbnew.VECTOR2I(int(t[4]),int(t[5]))); w.SetEnd(pcbnew.VECTOR2I(int(t[6]),int(t[7]))); b.Add(w); w.SetNet(b.FindNet(names[t[1]]))
    else:
        w=pcbnew.PCB_VIA(b); w.SetWidth(int(t[2])); w.SetDrill(int(t[3])); w.SetPosition(pcbnew.VECTOR2I(int(t[4]),int(t[5]))); m=int(t[6]); ls=[i for i in range(len(cu)) if m>>i&1]
        if len(ls)<len(cu): w.SetViaType(pcbnew.VIATYPE_BLIND); w.SetLayerPair(cu[ls[0]],cu[ls[-1]])
        b.Add(w); w.SetNet(b.FindNet(names[t[1]]))
b.BuildConnectivity(); pcbnew.ZONE_FILLER(b).Fill(b.Zones()); pcbnew.SaveBoard(out+'/b.kicad_pcb',b)
a=pcbnew.LoadBoard(out+'/a.kicad_pcb')
for t in list(a.GetTracks()):
    if not t.IsLocked(): a.Delete(t)
a.BuildConnectivity(); pcbnew.ZONE_FILLER(a).Fill(a.Zones()); pcbnew.SaveBoard(out+'/a.kicad_pcb',a)
A,B=drc(out+'/a.kicad_pcb'),drc(out+'/b.kicad_pcb')
key=lambda v:(v['type'],tuple(sorted(i['uuid'] for i in v['items'])))
old={key(v) for v in A['violations']}; new=[v for v in B['violations'] if key(v) not in old]
cnt=collections.Counter((v['severity'][0],v['type']) for v in new)
import re
un=B['unconnected_items']; r0=0
for v in un:
    n=re.search(r'\[([^\]]*)\]',v['items'][0]['description']); 
    if n and use.get(n.group(1))==0: r0+=1
print('  unconnected before',len(A['unconnected_items']),'after',len(un),'of routed nets',r0,'our open',op,'| new:',dict(cnt))
seen=collections.Counter()
for v in new:
    if v['type'] in('silk_over_copper','silk_overlap','track_dangling','via_dangling','isolated_copper','starved_thermal'): continue
    seen[v['type']]+=1
    if seen[v['type']]<=int(os.environ.get('SHOW','2')): print('    ',v['type'],v['description'][:150],'|',' / '.join(i['description'][:70]+str(i['pos']) for i in v['items']))
