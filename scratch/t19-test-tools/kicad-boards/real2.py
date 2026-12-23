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
R='Resistor_SMD','R_0603_1608Metric';LED='LED_SMD','LED_0603_1608Metric'
S8='Package_SO','SOIC-8_3.9x4.9mm_P1.27mm'
import glob
C='Connector_PinHeader_2.54mm','PinHeader_1x04_P2.54mm_Vertical_SMD_Pin1Left'
F='TestPoint','TestPoint_Pad_1.5x1.5mm'
mk('g1',[(*S8,0,(.5,0),(120,110)),(*R,0,None,(140,110)),(*R,0,None,(140,130))])
mk('g1b',[(*S8,0,(.5,0),(120,110)),(*R,0,None,(140,110)),(*R,0,None,(140,130))],(0,0))
mk('g2',[(*S8,0,(0,.45),(120,110)),(*R,0,None,(140,110)),(*R,0,None,(140,130))])
mk('g3',[(*S8,0,(.5,0),(120,110)),(*S8,90,(.5,0),(140,110)),(*S8,0,(.5,0),(120,130))])
