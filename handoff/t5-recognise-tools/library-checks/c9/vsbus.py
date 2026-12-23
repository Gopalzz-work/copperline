# ICs with a pin VS, HS, SW.. and a gate output, on a DC bus with a capacitor. Q1 has its drain on the bus.
import sys,re,subprocess,collections,glob,os
sys.path.insert(0,'/tmp/k/w/c7'); from lib import parse
C=collections.Counter(); seen=set()
cl=lambda n: re.sub(r'[~{}_^ ]','',n).upper()
RET=re.compile(r'(VS|HS|VS[ABC]|SW|LX|PH|PHASE|SRC|SOURCE|S|TS)\d?$'); G=re.compile(r'(GATE|HGATE|DGATE|G|GD|DRV|DR|HO|HG|UGATE|TG|DH|DRVH|HDRV|GH|EXT|OUT|HIDRV|TGUP|GATE1)\d?$')
for lib in sys.argv[1:]:
    try: r=parse('/usr/share/kicad/symbols/%s.kicad_sym'%lib)
    except Exception: continue
    for v in (r.values() if isinstance(r,dict) else r):
        key=tuple(v['pins'])
        if key in seen or len(key)<4 or len(key)>80: continue
        seen.add(key)
        rp=[p for p in key if RET.match(cl(p[1]))]; gp=[p for p in key if G.match(cl(p[1])) and p[0]!='power_in']
        if not rp or not gp: continue
        L=['U1|SOIC-8|X100']
        for p in key:
            t,n,no=p; c=cl(n)
            net='BUS' if p in rp else 'G' if p==gp[0] else 'GND' if re.search('GND|^VSS|^EP$|^PAD$|^COM$',c) else '+48V' if t=='power_in' else 'N_'+no
            L.append(f'.{no}|{n}|{t}|{net}')
        for fet in ('.2|S|passive|+48V\n.3|D|passive|BUS',):
          for kind in ('L','Q'):
            X=['Q1|TO-263|N','.1|G|passive|G',fet,'C1|C|1u','.1||passive|+48V','.2||passive|GND','C2|C|22u','.1||passive|BUS','.2||passive|GND']
            X+=['D1|D_SMA|SS34','.1|K|passive|BUS','.2|A|passive|GND','L1|L|10u','.1||passive|BUS','.2||passive|VF','C3|C|1u','.1||passive|VF','.2||passive|GND'] if kind=='L' else ['Q2|SOT-23|N','.1|G|passive|DIS','.2|D|passive|BUS','.3|S|passive|GND','U2|QFN|MCU','.1|PA0|output|DIS','.2|VSS|power_in|GND']
            open('/tmp/k/w/c9/vb.t','w').write('\n'.join(L+X)+'\n')
            o=subprocess.run(['/tmp/k/w/ov3/show','/tmp/k/w/c9/vb.t'],capture_output=True,text=True).stdout
            m=[l for l in o.splitlines() if re.match(r'\??converter',l)]
            k='none' if not m else 'possible' if m[0][0]=='?' else 'CERTAIN'; C[(kind,k)]+=1
            if k=='CERTAIN' and kind=='L': print(lib,'|',v['desc'][:60],'|',' '.join(p[1] for p in key)[:170])
print(C)
