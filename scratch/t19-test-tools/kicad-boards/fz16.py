import random,sys,shutil,subprocess,os,json,time
S='/path/to/work';F='/home/user/copperline/fixtures/fab/'
seed=int(sys.argv[1]);R=random.Random(seed);end=time.time()+150;n=0;slow=0;pas=0
nums=[b'0',b'-1',b'1',b'2147483647',b'-2147483648',b'9999999999999999999',b'1e308',b'-0.0000001',b'999.999',b'nan',b'']
import re
while time.time()<end:
  k=R.choice(['mini','margins','pads','round','arcs']);d='fz_%d'%seed;shutil.rmtree(d,ignore_errors=True);shutil.copytree(F+k,d)
  for _ in range(R.randrange(1,4)):
    f=d+'/'+R.choice([x for x in os.listdir(d) if not x.endswith(('.png','.pdf','.step'))]);b=bytearray(open(f,'rb').read())
    op=R.randrange(5)
    if not b: continue
    if op==0:
      ms=list(re.finditer(rb'-?\d+(\.\d+)?',b));m=R.choice(ms);b[m.start():m.end()]=R.choice(nums)
    elif op==1: i=R.randrange(len(b));b[i]=R.randrange(256)
    elif op==2: i=R.randrange(len(b));del b[i:i+R.randrange(1,60)]
    elif op==3:
      L=bytes(b).split(b'\n');i=R.randrange(len(L));L[i:i]=[R.choice(L)]*R.choice([1,2,500]);b=bytearray(b'\n'.join(L))
    else: i=R.randrange(len(b));b[i:i]=R.choice([b'%',b'*',b'"',b'(',b'[',b'{',b'G36*',b'G37*',b'D01*',b'%LPC*%',b'\\u0000',b'\x00',b','*50])
    open(f,'wb').write(b)
  a=['--rotations',F+'rotations.json','--access',F+'access.json'] if R.random()<.3 else []
  if R.random()<.7: a+=['--board',F+'fab-%s.kicad_pcb'%k]
  t=time.time();r=subprocess.run([S+'/san/copperline','check','package',d,'--profile',R.choice(['/home/user/copperline/profiles/fab-jlcpcb.json',F+'profile-strict.json'])]+a,capture_output=True);t=time.time()-t
  slow=max(slow,t);n+=1
  try: json.loads(r.stdout.decode('utf8'));ok=True
  except Exception: ok=False
  if r.stderr or not ok or r.returncode not in(0,2,3): shutil.copytree(d,'fzbad_%d_%d'%(seed,n));print('BAD',seed,n,r.returncode,r.stderr[:300],a,flush=True)
print(seed,n,'runs, slowest',round(slow,1))
