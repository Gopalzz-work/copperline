import subprocess,sys,json,shutil,os,glob
D='/path/to/work'
BIN=os.environ.get('BIN',D+'/b/copperline')
def chk(d,b=None,bin=BIN):
  r=subprocess.run([bin,'check','package',d,'--profile','/home/user/copperline/profiles/fab-jlcpcb.json']+(['--board',b] if b else []),capture_output=True)
  try:j=json.loads(r.stdout)
  except Exception as e: return {'bad':r.returncode,'err':r.stderr[-300:]}
  return j
def fails(j):
  if 'bad' in j or 'error' in j:return str(j)[:300]
  from collections import Counter
  return dict(Counter((f['check'],f['code']) for f in j['failures']))
def nc(j): return sorted({(f['check'],f['reason'],f.get('object')) for f in j.get('not_checked',[]) if f['check'] not in('kicad_proof','test_access','rotation','record','bom','placement','npth_hole_tolerance')},key=str)
