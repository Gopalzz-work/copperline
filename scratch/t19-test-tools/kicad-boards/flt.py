from ev import *
import re
a,z=map(int,sys.argv[1:3])
def cp(i,tag):
  d='x_%s_%s'%(tag,os.environ.get('T',''));shutil.rmtree(d,ignore_errors=True);shutil.copytree('or_%d'%i,d);return d
def body(t):
  k=t.index('%LPD*%') if '%LPD*%' in t else 0
  return t[:k],t[k:]
def aux(b,new,out):
  t=open(b).read()
  t=re.sub(r'\n\t\t\(aux_axis_origin [^)]*\)','',t)
  if new: t=t.replace('(setup','(setup\n\t\t(aux_axis_origin %s %s)'%new,1)
  open(out,'w').write(t)
for i in range(a,z+1):
  b='r%d.kicad_pcb'%i
  if not os.path.exists(b):continue
  for w in(b,None):
    f=fails(chk('or_%d'%i,w))
    if f:print(i,'GOOD','board' if w else 'nob',f)
  # swap
  d=cp(i,'swap');p=glob.glob(d+'/*F_Cu.gtl')[0];q=glob.glob(d+'/*B_Cu.gbl')[0]
  t=open(p).read();u=open(q).read()
  def fn(t): return re.search(r'%TF.FileFunction,[^*]*\*%',t).group(0)
  open(p,'w').write(u.replace(fn(u),fn(t)));open(q,'w').write(t.replace(fn(t),fn(u)))
  for w in(b,None):
    f=fails(chk(d,w)); 
    if not f: print(i,'SWAP not found',bool(w))
    elif not ({'point_without_copper','net_differs','track_missing','pad_differs','open_net','point_missing'}&{k[1] for k in f}): print(i,'SWAP',bool(w),f)
  d=cp(i,'nodrl');[os.remove(x) for x in glob.glob(d+'/*-PTH.drl')]
  for w in(b,None):
    f=fails(chk(d,w))
    odd={k:v for k,v in f.items() if k[1] not in('hole_missing','missing_file','open_net')} if isinstance(f,dict) else f
    if odd: print(i,'NODRL',bool(w),f)
  for new in(None,(33.3,55.5),(102.54,100),(110.54,140)):
    aux(b,new,'aux%s.kicad_pcb'%os.environ.get('T',''))
    f=fails(chk('or_%d'%i,'aux%s.kicad_pcb'%os.environ.get('T','')))
    if f: print(i,'AUX',new,f)
