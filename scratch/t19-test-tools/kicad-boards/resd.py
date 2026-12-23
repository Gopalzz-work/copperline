import sys,glob,random,shutil,subprocess,json,os,re
S='/path/to/work'
src=sys.argv[1];n=int(sys.argv[2]);R=random.Random(int(sys.argv[3]))
base='rs_'+src;shutil.rmtree(base,ignore_errors=True);shutil.copytree(src,base)
d=[x for x in glob.glob(base+'/*PTH.drl') if 'NPTH' not in x][0]
txt=open(d).read().split('\n');hs=[i for i,l in enumerate(txt) if l[:1]=='X']
nl=open(base+'/x.d356').read().split('\n');m=int(int(src.split('_')[2])**.5);p=140/(m+1) if 0 else 140/((int(src.split('_')[2]))**.5+1)
def r(v): return int(round(v*10000/25.4))
bad={}
for t in range(n):
  ax,ay=130+R.random()*50,130+R.random()*50
  out=[]
  for l in nl:
    g=re.match(r'(317|327)V(\d+) ',l)
    if g:
      k=int(g[2]);x=105+(k//m)*p;y=105+(k%m)*p
      q=re.search(r'X([+-]\d+)Y([+-]\d+)',l)
      l=l[:q.start()]+'X%+07dY%+07d'%(r(x-ax),r(ay-y))+l[q.end():]
    elif l[:3] in('327','317'): continue
    out.append(l)
  open(base+'/x.d356','w').write('\n'.join(out))
  # delete corners + few holes
  dl=set(R.sample(hs,3));
  ex={hs[0],hs[-1],hs[m-1],hs[-m]} if t%2 else set()
  dl|=ex
  open(d,'w').write('\n'.join(l for i,l in enumerate(txt) if i not in dl))
  res=[]
  for b in('b/copperline','r15old_copperline'):
    j=json.loads(subprocess.run([S+'/'+b,'check','package',base,'--profile','/home/user/copperline/profiles/fab-jlcpcb.json'],capture_output=True,text=True).stdout)
    c={}
    for f in j['checks']:
      if f['check'] in('drill','connections'): c[f['check']]=(f['state'],f['failed'])
    res.append(c)
  print(t,len(dl),res[0], '' if res[0]==res[1] else res[1],flush=True)
