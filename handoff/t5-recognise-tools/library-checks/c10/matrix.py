import subprocess
SHOW='/tmp/k/w/show'
hi="HO HG UGATE HGATE DRVH TG GH HDRV DH UG HVG HIDRV GATEH".split(); 
lo=dict(HO='LO',HG='LG',UGATE='LGATE',HGATE='LGATE',DRVH='DRVL',TG='BG',GH='GL',HDRV='LDRV',DH='DL',UG='LG',HVG='LVG',HIDRV='LODRV',GATEH='GATEL')
ret="VS HS SH SW PHASE LX TS PH OUT BRIDGE SWN".split()
bad={}
for h in hi:
  for r in ret:
    for n in ([('',)] if h in('HVG','GATEH') else [('',),('1','2'),('A','B')]):
      for extra in 'none','boot','vs':
        L=['U1|QFN|DRV','.GND|GND|power_in|GND','.VDD|VDD|power_in|+12V'];exp=[]
        if extra=='vs': L.append('.VS|VS|power_in|VMOT_RAW')
        P=['C1|C|10u','.1||passive|+48V','.2||passive|GND','C2|C|1u','.1||passive|+12V','.2||passive|GND','C9|C|1u','.1||passive|VMOT_RAW','.2||passive|GND','J1|Conn|M']+[f'.{i}||passive|M{i}' for i in range(len(n))]
        for i,c in enumerate(n):
          L+=[f'.H{i}|{h}{c}|output|H{i}',f'.L{i}|{lo[h]}{c}|output|L{i}',f'.R{i}|{r}{c}|passive|M{i}']
          if extra=='boot': L.append(f'.B{i}|BST{c}|passive|B{i}')
          P+=[f'Q{i}1|SO8|N',f'.1|G|input|H{i}','.2|D|passive|+48V',f'.3|S|passive|M{i}',f'Q{i}2|SO8|N',f'.1|G|input|L{i}',f'.2|D|passive|M{i}','.3|S|passive|GND',f'C5{i}|C|1n',f'.1||passive|M{i}','.2||passive|GND']
        open('/tmp/k/w/c10/mx.txt','w').write('\n'.join(L+P)+'\n')
        o=subprocess.run([SHOW,'/tmp/k/w/c10/mx.txt'],capture_output=True,text=True).stdout.splitlines()
        conv=sum(x.startswith('converter') for x in o); gd=sum(x.startswith('gate_driver') for x in o)
        rloop=all(any('switching.loop_length' in x and f'S:U1.H{i} ' in x and f'S:U1.R{i}' in x for x in o) for i in range(len(n)))
        vs=extra!='vs' or any(x.startswith('decoupling') and 'VMOT_RAW' in x for x in o)
        if conv!=len(n) or gd!=2*len(n) or not rloop or not vs: bad.setdefault((r,extra),[]).append((h+'/'.join(n),conv,gd,rloop,vs))
for k,v in bad.items(): print(k,len(v),v[:6])
