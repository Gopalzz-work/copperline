from sweep import *
import re
T='ft'
def fresh(d):
  shutil.rmtree(T,ignore_errors=True);shutil.copytree(d,T)
def g(p): return glob.glob(T+'/'+p)[0]
def nodrl(i): os.remove(g('*-PTH.drl'))
def nonpth(i): os.remove(g('*-NPTH.drl'))
def swap(i):
  a,b=g('*F_Cu*'),g('*B_Cu*');x,y=open(a).read(),open(b).read()
  fx=re.search(r'%TF.FileFunction[^*]*\*%',x)[0];fy=re.search(r'%TF.FileFunction[^*]*\*%',y)[0]
  open(a,'w').write(y.replace(fy,fx));open(b,'w').write(x.replace(fx,fy))
def foreign(i):
  j=i%90+1
  shutil.copy('../review13/or_%d/x.d356'%j,T+'/x.d356')
def delpad(i):
  a=g('*F_Cu*');x=open(a).read().split('\n');k=[n for n,l in enumerate(x) if l.endswith('D03*')]
  if not k:
    a=g('*B_Cu*');x=open(a).read().split('\n');k=[n for n,l in enumerate(x) if l.endswith('D03*')]
  del x[R.choice(k)];open(a,'w').write('\n'.join(x))
def movepad(i):
  a=g('*F_Cu*');x=open(a).read().split('\n');k=[n for n,l in enumerate(x) if l.endswith('D03*')]
  if not k:
    a=g('*B_Cu*');x=open(a).read().split('\n');k=[n for n,l in enumerate(x) if l.endswith('D03*')]
  n=R.choice(k);x[n]=re.sub(r'X(-?\d+)',lambda m:'X%d'%(int(m[1])+3000000),x[n]);open(a,'w').write('\n'.join(x))
def nocu(i): os.remove(g('*F_Cu*'))
def nobcu(i): os.remove(g('*B_Cu*'))
def rowswap(i): # two nets exchanged in the netlist
  p=T+'/x.d356';t=open(p).read().split('\n');k=[n for n,l in enumerate(t) if l[:3] in('317','327')]
  if len(k)<2:return
  a,b=k[0],k[-1];x,y=t[a],t[b];t[a]=x[:3]+y[3:17]+x[17:];t[b]=y[:3]+x[3:17]+y[17:];open(p,'w').write('\n'.join(t))
def sel(j):
  f=fails(j);f=f if isinstance(f,str) else {k[0][:4]+':'+k[1]:v for k,v in f.items() if k[0] in('drill','connections','copper','files')}
  return f,sorted({(x[0][:4],x[1]) for x in nc(j) if x[0] in('drill','connections')}),j.get('ok')
if __name__=='__main__':
  for fn in(nodrl,nonpth,swap,foreign,delpad,movepad,nocu,nobcu,rowswap):
    for i in range(1,91):
      d='../review13/or_%d'%i
      if os.path.exists(d+'.log'):
        fresh(d);
        try:fn(i)
        except IndexError:continue
        for b in(None,'../review13/r%d.kicad_pcb'%i):
          n=sel(chk(T,b));o=sel(chk(T,b,OLD))
          print(fn.__name__,i,'board' if b else 'none',n,'' if n==o else '   OLD %s'%(o,))
