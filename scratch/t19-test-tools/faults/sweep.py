from ev import *
import re,random
R=random.Random(3)
OLD=D+'/r13old_copperline'
K={('edge_clearance','below_limit'),('clearance','below_limit')}
def shift(b,dx,dy,o='tmp.kicad_pcb'):
  t=open(b).read()
  t,n=re.subn(r'\(aux_axis_origin ([-\d.]+) ([-\d.]+)\)',lambda m:'(aux_axis_origin %g %g)'%(float(m[1])+dx,float(m[2])+dy),t)
  if not n: t=t.replace('(setup','(setup (aux_axis_origin %g %g)'%(100+dx,100+dy),1)
  open(o,'w').write(t);return o
def show(tag,j,extra=''):
  f=fails(j);f=f if isinstance(f,str) else {k:v for k,v in f.items() if k[0] in('drill','connections','copper','placement','outline')}
  n=[x for x in nc(j) if x[0] in('drill','connections') ]
  if f or n: print(tag,extra,f,n)
if __name__=='__main__':
  src,pre,rng=sys.argv[1],sys.argv[2],range(int(sys.argv[3]),int(sys.argv[4])+1)
  for i in rng:
    d='%s/%s%d'%(src,pre,i);b='%s/r%d.kicad_pcb'%(src,i)
    if not os.path.isdir(d):continue
    show(i,chk(d,b),'board');show(i,chk(d),'none');
    for dx,dy in((.25,.1),(2.54,0),(8,0),(33,-7)): show(i,chk(d,shift(b,dx,dy)),'moved%g'%dx)
