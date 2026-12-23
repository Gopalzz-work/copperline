import json,subprocess,sys,os,time
S='/path/to/work/'
def chk(d,b=None,binp=S+'b/copperline',prof='/home/user/copperline/profiles/fab-jlcpcb.json',extra=()):
    a=[binp,'check','package',d,'--profile',prof]
    if b:a+=['--board',b]
    t=time.time()
    r=subprocess.run(a+list(extra),capture_output=True)
    try:j=json.loads(r.stdout.decode('utf-8'))
    except Exception as e:return {'bad':str(e),'rc':r.returncode,'out':r.stdout[:300],'err':r.stderr[:500]}
    j['rc']=r.returncode;j['t']=time.time()-t;j['stderr']=r.stderr[:500].decode('latin1')
    return j
def fl(j,only=None):
    if 'bad' in j or 'error' in j:return j
    return {c['check']:c['failed'] for c in j['checks'] if c['failed'] and (not only or c['check'] in only)}
def nc(j,skip=('kicad_proof','test_access','rotation','record')):
    if 'bad' in j or 'error' in j:return []
    return [(n['check'],n['reason'],n.get('object')) for n in j['not_checked'] if n['check'] not in skip]
