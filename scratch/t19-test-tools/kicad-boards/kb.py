import pcbnew as P,subprocess
exec(open('real2.py').read().split("def mk")[0])
b=P.CreateEmptyBoard();n=0
for i in range(104):
    f=P.FootprintLoad(L+'Button_Switch_Keyboard.pretty','SW_Cherry_MX_1.00u_PCB');f.SetReference('SWITCH%d'%(i+1));b.Add(f)
    f.SetPosition(P.VECTOR2I_MM(50+19.05*(i%13),50+19.05*(i//13)))
    for p in f.Pads():
        if p.GetNumber():
            n+=1;nn=P.NETINFO_ITEM(b,'N%d'%n);b.Add(nn);p.SetNet(nn)
for a,c in [((35,35),(300,35)),((300,35),(300,210)),((300,210),(35,210)),((35,210),(35,35))]:
    s=P.PCB_SHAPE(b);s.SetStart(P.VECTOR2I_MM(*a));s.SetEnd(P.VECTOR2I_MM(*c));s.SetLayer(P.Edge_Cuts);s.SetWidth(P.FromMM(.1));b.Add(s)
b.GetDesignSettings().SetAuxOrigin(P.VECTOR2I_MM(69.05,50));b.Save('kb.kicad_pcb')
subprocess.run(['bash','../review14/exp.sh','kb.kicad_pcb','kbo'])
import shutil,os,re
def show(l,d,bd=None):
    j=chk(d,bd);print(l,fl(j),nc(j)[:4],j.get('netlist_origin'),round(j['t'],2))
show('clean',"kbo");show('clean b',"kbo",'kb.kicad_pcb')
t=open('kb.kicad_pcb').read();open('kb2.kicad_pcb','w').write(re.sub(r'\(aux_axis_origin [^)]*\)','(aux_axis_origin 50 50)',t));show('changed','kbo','kb2.kicad_pcb')
for k in('PTH','row','1hole','1pad'):
    shutil.rmtree('kbf',ignore_errors=True);shutil.copytree('kbo','kbf')
    f='kbf/kb-PTH.drl'
    if k=='PTH':os.remove(f)
    if k in('row','1hole'):
        T=open(f).read().split('\n');z=[i for i,x in enumerate(T) if x.startswith('X')]
        for i in reversed(z[:20] if k=='row' else z[5:6]):del T[i]
        open(f,'w').write('\n'.join(T))
    if k=='1pad':
        T=open('kbf/kb-F_Cu.gtl').read().split('\n');z=[i for i,x in enumerate(T) if x.endswith('D03*')];del T[z[7]];open('kbf/kb-F_Cu.gtl','w').write('\n'.join(T))
    show(k,'kbf');show(k+' b','kbf','kb.kicad_pcb');show(k+' chg','kbf','kb2.kicad_pcb')
