import random,os,re,shutil,subprocess,sys,json
from concurrent.futures import ProcessPoolExecutor
S='/path/to/work'; F='/home/user/copperline/fixtures/fab/'; PR='/home/user/copperline/profiles/fab-jlcpcb.json'
SETS={'mini':'fab-mini.kicad_pcb','margins':'fab-margins.kicad_pcb','round':'fab-round.kicad_pcb','pads':'fab-pads.kicad_pcb'}
def view(d,b):
    p=subprocess.run([S+'/b/copperline','check','package',d,'--profile',PR,'--board',F+b],capture_output=True,text=True)
    j=json.loads(p.stdout); return (json.dumps(j['failures']),json.dumps([(n['check'],n['reason'],n.get('object')) for n in j['not_checked']]))
def job(a):
    name,f,kind,i,new=a; d=f'{S}/pf/s{os.getpid()}'
    shutil.rmtree(d,ignore_errors=True); shutil.copytree(F+name,d); 
    if os.path.exists(d+'/copperline-package.json'): os.remove(d+'/copperline-package.json')
    if f: open(d+'/'+f,'w').write(new)
    return a[:4],view(d,SETS[name])
def main():
    J=[];base={}
    for name in sys.argv[1:] or SETS:
        base[name]=job((name,None,0,0,''))[1]
        for f in sorted(os.listdir(F+name)):
            if re.search(r'png|step|pdf|package\.json',f): continue
            L=open(F+name+'/'+f).read().split('\n')
            for i,l in enumerate(L):
                if not l.strip() or l.startswith('G04') : continue
                if re.search(r'^%T|^;|^0 |^G0|Silk|gbrjob',l+f) : continue
                def add(kind,x): J.append((name,f,kind+' '+l[:70],i,'\n'.join(L[:i]+x+L[i+1:])))
                add('dup',[l,l])
                if i+1<len(L) and L[i+1].strip(): J.append((name,f,'swp '+l[:50]+' <> '+L[i+1][:50],i,'\n'.join(L[:i]+[L[i+1],l]+L[i+2:])))
                if re.match(r'D\d+\*$',l):
                    for a in re.findall(r'%ADD(\d+)',open(F+name+'/'+f).read()):
                        if 'D%s*'%a!=l: add('ap D'+a+' for',['D%s*'%a])
                if re.match(r'[XY].*D0[123]\*',l) or l.startswith('3') and f.endswith('d356') or re.match('^X[-0-9.]*Y',l) or f.endswith('pos.csv'):
                    for q in re.finditer(r'\d+',l):
                        v=q.group(0)
                        if len(v)<4 and '.' not in l: continue
                        big=re.match(r'[XY].*D0[123]\*',l)
                        for dv in ((30000,-30000) if big else (12,-12) if 'd356' in f else (1,)):
                            w=str(abs(int(v)+dv)).zfill(len(v)); add('mv%d'%dv,[l[:q.start()]+w+l[q.end():]])
                if l.startswith('%ADD') or l[:2] in('4,','1,','20') or re.match(r'-?\d\.\d+,',l) :
                    qs=list(re.finditer(r'\d+\.\d+',l))
                    for q in (qs if len(qs)<12 else random.Random(i).sample(qs,6)):
                        add('ad%d'%q.start(),[l[:q.start()]+'%.6f'%(float(q.group(0))+0.03)+l[q.end():]])
    print(len(J))
    with ProcessPoolExecutor(4) as ex:
        for a,v in ex.map(job,J,chunksize=20):
            if v==base[a[0]]: print(a[0],a[1],a[3],a[2])
main()
