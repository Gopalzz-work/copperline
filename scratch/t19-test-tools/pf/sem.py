import os,re,shutil,subprocess,sys,json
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
                J.append((name,f,'del '+l[:70],i,'\n'.join(L[:i]+L[i+1:])))
                m=list(re.finditer(r'\d+',l))
                for q in m[-3:]:
                    v=q.group(0); w=str(int(v)+max(1,int(v)//10)).zfill(len(v))
                    J.append((name,f,'num '+l[:q.start()]+'['+w+']'+l[q.end():][:40],i,'\n'.join(L[:i]+[l[:q.start()]+w+l[q.end():]]+L[i+1:])))
    print(len(J))
    with ProcessPoolExecutor(4) as ex:
        for a,v in ex.map(job,J,chunksize=20):
            if v==base[a[0]]: print(a[0],a[1],a[3],a[2])
main()
