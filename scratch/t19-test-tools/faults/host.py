import shutil,random,re,sys,time
from ev import *
R=random.Random(5)
src='oa_smdgrid'
def mk(tag,holes,same,npts=130000,npads=65000):
  d='h_'+tag;shutil.rmtree(d,ignore_errors=True);shutil.copytree(src,d)
  g=glob.glob(d+'/*F_Cu.gtl')[0];t=open(g).read()
  i=t.rindex('M02*');fl=''.join('X%dY%dD03*\n'%(110000000 if same else 100000000+R.randrange(60000)*1000,-110000000-(k*300 if same else R.randrange(30000)*1000)) for k in range(npads))
  dm=re.search(r'\nD(\d+)\*\n',t).group(1)
  t=t[:i].replace('%TD*%','')+'%TO.P,U1,1*%\n%TO.N,A*%\nD'+dm+'*\n'+fl+'M02*\n';open(g,'w').write(t)
  if holes:
    p=glob.glob(d+'/*-PTH.drl')[0]
    h=open(p).read();open(p,'w').write(h.split('%\n')[0].rstrip()+'\n'+'T1C1.000\n%\nG90\nG05\nT1\n'+''.join('X%.3fY%.3f\n'%(110 if same else 100+R.randrange(60000)/1000,-110-(k*.0003 if same else R.randrange(30000)/1000)) for k in range(npads))+'M30\n')
  n=d+'/x.d356';L=open(n).read().split('\n');hd=[l for l in L if l[:1] in 'CP'and l]
  pts=[]
  for k in range(npts):
    x=1000 if same else R.randrange(30000);y=R.randrange(30000)
    pts.append('%sN%-13d   U1    -1    %s A01X+%06dY+%06dX0000Y0000R000 S0      '%('317' if holes else '327',k%1000,'D0394PA00' if 0 else ('D0394P' if holes else '      '),x,y))
  pts=[ (p[:32]+('D0394P' if holes else '      ')+'A01X+%06dY+%06dX0000Y0000R000 S0      '%(int(p.split('X+')[1][:6]),int(p.split('Y+')[1][:6]))) for p in pts]
  open(n,'w').write('\n'.join(hd+pts+['999',''])) 
  return d
for tag,h,s in(('a',False,True),('b',False,False),('c',True,True),('d',True,False)):
  d=mk(tag,h,s)
  for w in('smdgrid.kicad_pcb',None):
    t=time.time();j=chk(d,w);print(tag,bool(w),round(time.time()-t,1),'s',{k:v for k,v in list(fails(j).items())[:6]} if isinstance(fails(j),dict) else fails(j),nc(j)[:3])
