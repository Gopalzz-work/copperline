from run1 import *
import glob,re
for d in sorted(glob.glob('out_*/')):
    n=d[4:-1]; b='bd/%s.kicad_pcb'%n
    t=open(b).read(); m=re.search(r'\(aux_axis_origin ([^)]*)\)',t)
    for bb in (b,None):
        j=chk(d,bb)
        if 'checks' not in j: print(n,j);continue
        print(n,'aux',m and m[1],'board' if bb else 'none','%.1fs'%j['t'],{k:v for k,v in fl(j).items() if k in('files','layers','export','drill','connections','copper','outline','openings','placement','bom')},[x for x in nc(j) if x[0] in('drill','connections','copper','outline','openings','export','layers')],j['netlist_origin'])
