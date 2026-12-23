import pcbnew as P,sys,subprocess
from run1 import *
L='/usr/share/kicad/footprints/'
def mk(name,parts,aux=(101.5,139.25)):
    b=P.CreateEmptyBoard()
    for a,c in [((90,90),(160,90)),((160,90),(160,150)),((160,150),(90,150)),((90,150),(90,90))]:
        s=P.PCB_SHAPE(b);s.SetStart(P.VECTOR2I_MM(*a));s.SetEnd(P.VECTOR2I_MM(*c));s.SetLayer(P.Edge_Cuts);s.SetWidth(P.FromMM(.1));b.Add(s)
    n=0
    for i,(lib,fp,rot,off,pos) in enumerate(parts):
        f=P.FootprintLoad(L+lib+'.pretty',fp);f.SetReference('U%d'%(i+1));b.Add(f);f.SetPosition(P.VECTOR2I_MM(*pos))
        for p in f.Pads():
            n+=1;nn=P.NETINFO_ITEM(b,'N%d'%n);b.Add(nn);p.SetNet(nn)
            if off:
                p.SetOffset(P.VECTOR2I_MM(*off))
        f.SetOrientationDegrees(rot)
    b.GetDesignSettings().SetAuxOrigin(P.VECTOR2I_MM(*aux))
    b.Save('r_%s.kicad_pcb'%name)
    subprocess.run(['bash','../review14/exp.sh','r_%s.kicad_pcb'%name,'rout_'+name])
    for l,bd in (('none',None),('board','r_%s.kicad_pcb'%name)):
        j=chk('rout_'+name,bd);print(name,l,fl(j),nc(j)[:4],[ (f['code'],f.get('object')) for f in j.get('failures',[]) if f['check']=='connections'][:4],flush=True)
A='Oscillator','Oscillator_SMD_Abracon_ABLNO';B='RF_Mini-Circuits','Mini-Circuits_BK377';R='Resistor_SMD','R_0603_1608Metric'
S8='Package_SO','SOIC-8_3.9x4.9mm_P1.27mm'
mk('ablno',[(*A,0,None,(120,110))])
mk('ablno_r',[(*A,0,None,(120,110)),(*R,0,None,(140,110))])
mk('ablno2',[(*A,0,None,(120,110)),(*A,90,None,(140,120)),(*R,90,None,(140,140))])
mk('bk',[(*B,0,None,(120,110)),(*R,0,None,(140,110))])
mk('off2',[(*S8,0,(.3,0),(120,110)),(*R,0,(0,.2),(140,110))])
mk('off3',[(*S8,0,(.3,0),(120,110)),(*S8,90,(.3,0),(140,110)),(*S8,0,(.3,0),(120,130))])
mk('off4',[(*S8,0,(.3,0),(120,110)),(*R,0,(.3,0),(140,110)),(*R,90,(.3,0),(140,130))])
mk('off5',[(*S8,0,(.3,0),(120,110)),(*R,0,None,(140,110)),(*R,90,None,(140,130))])
