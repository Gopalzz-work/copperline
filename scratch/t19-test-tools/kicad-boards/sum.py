import json,sys
d=json.load(open(sys.argv[1]))
if 'error' in d: print(d['error']);sys.exit()
print('ok',d['ok'],'total',d['failures_total'])
from collections import Counter
c=Counter()
for f in d['failures']:
  c[f['check'],f['code']]+=1
  if c[f['check'],f['code']]<=4: print('  F',f['check'],f['code'],f['object'],'|',f.get('other'),f.get('x'),f.get('y'),f.get('measured'),f.get('limit'))
for f in d['not_checked']:
  if f['check'] not in('kicad_proof','test_access','rotation','record','bom','placement'): print('  N',f['check'],f['reason'],f.get('object'))
print({k['check']:(k['failed'],k.get('below_recommended'),k.get('least')) for k in d['checks'] if k['check'] in('track_width','silk_line_width','copper','clearance')})
