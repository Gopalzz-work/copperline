from sweep import *
for i in range(int(sys.argv[1]),int(sys.argv[2])):
  b='st%d.kicad_pcb'%i;o='ost%d'%i
  r=subprocess.run(['python3','gen.py','s/stk.py',b],env=dict(os.environ,SEED=str(i)),capture_output=True,text=True)
  if not os.path.exists(b): print(i,'gen fail',r.stderr[-200:]);continue
  subprocess.run(['sh','exp.sh',b,o])
  info=[l for l in r.stdout.split('\n') if l.startswith('%d '%i)]
  a=[]
  for lab,bb in(('board',b),('none',None),('moved',shift(b,2.54,5))):
    j=chk(o,bb);f=fails(j);f={k:v for k,v in f.items() if k[0] in('drill','connections')} if isinstance(f,dict) else f
    n=[x for x in nc(j) if x[0] in('drill','connections') and x[2]!='--board']
    if f or n:a.append((lab,f,n))
  p=glob.glob(o+'/*-PTH.drl')
  if p:
    h='X' in open(p[0]).read();os.rename(p[0],'hold.drl')
    for lab,bb in(('nodrl board',b),('nodrl none',None)):
      j=chk(o,bb);f=fails(j);f={k:v for k,v in f.items() if k[0] in('drill','connections')} if isinstance(f,dict) else f
      if h and (not isinstance(f,dict) or ('drill','hole_missing') not in f or any(k[0]=='connections' for k in f)): a.append((lab,f,j.get('ok')))
    os.rename('hold.drl',p[0])
  if a: print(i,a,info[0][:300] if info else '')
