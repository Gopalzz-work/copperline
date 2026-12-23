# inline modules: pin orders, names, pitch; with/without an optocoupler
import subprocess,itertools,collections
R=collections.Counter()
for order in itertools.permutations([('VIN','power_in','+5V'),('GND','power_in','GND'),('0V','power_in','GND_ISO'),('+VO','power_out','+5V_ISO')]):
  for pos in ([0,1,2,3],[0,1,3,4],[0,1,3,5],[0,1,4,6],[0,2,4,6]):
    for nm in 'B0505S','X-DCDC':
      L=[f'U1|SIP|{nm}']+[f'.{i+1}|{a}|{t}|{n}|{p*2540}|0' for i,((a,t,n),p) in enumerate(zip(order,pos))]
      L+=['C1|C|1u','.1||passive|+5V','.2||passive|GND','C2|C|1u','.1||passive|+5V_ISO','.2||passive|GND_ISO']
      open('/tmp/k/w/c10/l.txt','w').write('\n'.join(L)+'\n')
      o=subprocess.run(['/tmp/k/w/show','/tmp/k/w/c10/l.txt'],capture_output=True,text=True).stdout.splitlines()
      m=[x for x in o if 'isolation U1' in x]; cl=[x.strip() for x in o if 'isolation.clearance' in x]
      k='none' if not m else 'possible' if m[0][0]=='?' else 'certain ok' if 'S:U1 ' in cl[0] and 'S:C' not in cl[0] else 'CERTAIN WRONG'
      R[(nm,tuple(pos),k)]+=1
      if k=='CERTAIN WRONG': print(nm,pos,[a for a,_,_ in order],cl)
for k,v in sorted(R.items()): print(k,v)
