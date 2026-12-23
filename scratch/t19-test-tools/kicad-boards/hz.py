import random,sys,os,shutil,subprocess,json,time
from run1 import S
seed=int(sys.argv[1]);end=time.time()+float(sys.argv[2]);R=random.Random(seed)
F='/home/user/copperline/fixtures/fab/'
W='hz%d'%seed;n=0;tm=0
TOK=[b'999999999',b'-2147483648',b'2147483647',b'1e308',b'nan',b'inf',b'1e-300',b'0',b'-1',b'0.0000001',b'99999999999999999999',b'"',b'\\ud800',b'\\u0000',b'\xff\xfe',b'\xed\xa0\x80',b'*',b'%',b'$1',b'$999x$2/0',b'\n',b'',b'D03*',b'G36*\n',b'G37*\n',b'%LPC*%',b'%SRX3Y3I1J1*%',b'M02*',b'X999999999999Y0D01*',b'(',b')',b',',b'G75*G02',b'I1J0',b'(xy 1e30 0)']
sets=[('mini','fab-mini'),('round','fab-round'),('margins','fab-margins'),('pads','fab-pads'),('arcs','fab-arcs')]
import re
while time.time()<end:
    d,b=R.choice(sets);shutil.rmtree(W,ignore_errors=True);shutil.copytree(F+d,W)
    shutil.copy(F+b+'.kicad_pcb',W+'.kicad_pcb');shutil.copy(F+'rotations.json',W+'.rot');shutil.copy(F+'access.json',W+'.acc')
    fs=[f for f in os.listdir(W) if not f.endswith(('.pdf','.png','.step'))]
    if R.random()<.8 and os.path.exists(W+'/copperline-package.json'):os.remove(W+'/copperline-package.json');fs.remove('copperline-package.json')
    for _ in range(R.choice([1,1,2,4])):
        p=R.choice([W+'/'+R.choice(fs)]*4+[W+'.kicad_pcb',W+'.rot',W+'.acc'])
        t=open(p,'rb').read()
        for _ in range(R.choice([1,1,3,10])):
            m=R.randrange(6);i=R.randrange(len(t)+1)
            if m<=2:
                ms=list(re.finditer(rb'-?\d+\.?\d*',t))
                if ms:
                    x=R.choice(ms);v=R.choice(TOK) if R.random()<.5 else str(R.choice([-1,1])*R.choice([1,2,10,1000,10**6,10**9,2**31])*R.random()).encode()
                    t=t[:x.start()]+v+t[x.end():]
            elif m==3:t=t[:i]+R.choice(TOK)+t[i:]
            elif m==4:
                L=t.split(b'\n');a=R.randrange(len(L));q=L[a:a+R.randrange(1,6)]
                if R.random()<.5:del L[a:a+len(q)]
                else:L[a:a]=q*R.choice([1,3,50])
                t=b'\n'.join(L)
            else:t=t[:i]+bytes([R.randrange(256)])+t[i+1:]
        open(p,'wb').write(t)
    a=[S+'san/copperline','check','package',W,'--profile','/home/user/copperline/profiles/fab-jlcpcb.json']
    if R.random()<.7:a+=['--board',W+'.kicad_pcb']
    if R.random()<.5:a+=['--rotations',W+'.rot']
    if R.random()<.5:a+=['--access',W+'.acc']
    t0=time.time();bad=''
    try:
        r=subprocess.run(a,capture_output=True,timeout=300)
        if r.returncode not in(2,3) or r.stderr:bad='rc%d %r'%(r.returncode,r.stderr[:1500])
        try:
            j=json.loads(r.stdout.decode('utf-8'))
            if 'e+' in r.stdout.decode() and 0:bad='x'
        except Exception as e:bad+=' json '+str(e)
    except subprocess.TimeoutExpired:bad='timeout'
    el=time.time()-t0;tm=max(tm,el);n+=1
    if bad or el>40:
        k='hzbad_%d_%d'%(seed,n);shutil.copytree(W,k,dirs_exist_ok=True)
        for e in('.kicad_pcb','.rot','.acc'):shutil.copy(W+e,k+e)
        print(k,round(el,1),' '.join(a[4:]),bad,flush=True)
print('end',seed,n,'max',round(tm,1))
