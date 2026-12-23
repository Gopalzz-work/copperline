import sys,re,subprocess,collections
sys.path.insert(0,'/tmp/k/w/c7'); from lib import parse
S='/tmp/k/w/show'; seen=set(); R=collections.Counter()
import glob,os
for n,v in parse('/usr/share/kicad/symbols/Converter_ACDC.kicad_sym').items():
    k=tuple(v['pins'])
    if k in seen or not k: continue
    seen.add(k)
    for ref in('U1','PS1'):
      for mode in range(3):
        for earth in('EARTH','PE','GND'):
          L=[];ac=[]
          for t,nm,no in v['pins']:
            w=re.sub(r'[^A-Z+-]','',nm.upper())
            if w in('AC','ACL','ACN','L','N'): net='ABCD'[len(ac)]; ac.append(net)
            elif re.search(r'^-|GND|COM|RTN|0V',nm.upper()) : net='GND'
            elif t=='no_connect': net=''
            elif re.search('V',nm.upper()): net='+5V'
            else: net='N'+no
            L.append(f'.{no}|{nm}|{t}|{net}')
          if len(ac)!=2: R['skip']+=1; continue
          o=[f'{ref}|Converter_ACDC:{v["fp"].split(":")[-1]}|{n}']+L+['C1|C_Disc|2n2 Y2',f'.1||passive|{"LF" if mode==1 else "A"}',f'.2||passive|{earth}','C2|C_Disc|2n2 Y2',f'.1||passive|{"NF" if mode==1 else "B"}',f'.2||passive|{earth}','C3|C|10u','.1||passive|+5V','.2||passive|GND','F1|Fuse|1A','.1||passive|LIVE','.2||passive|LF' if mode else '.2||passive|A','J1|Term|M','.1||passive|LIVE',f'.2||passive|{"NF" if mode else "B"}','.3||passive|EARTH','C5|C|100n X2',f'.1||passive|A','.2||passive|B']
          if mode: o+=['L1|L_R|1m','.1||passive|LF','.2||passive|A','L2|L_R|1m','.1||passive|NF','.2||passive|B']
          open('/tmp/k/w/c10/m.txt','w').write('\n'.join(o)+'\n')
          x=subprocess.run([S,'/tmp/k/w/c10/m.txt'],capture_output=True,text=True).stdout
          bad=[l for l in x.splitlines() if re.match(r'\??(converter|decoupling)',l) and re.search(r'\b(A|B|LF|NF)\b',l)]
          iso='isolation' in x
          R[('bad' if bad else 'ok'),'iso' if iso else 'noiso']+=1
          if bad or not iso: print(n,ref,mode,earth,bad[:2],[p[1] for p in v['pins']])
print(R)
