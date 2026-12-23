# Each output pin of ICs that are not converters, with a diode, an inductor and a capacitor. No match may be certain.
import sys,re,subprocess,collections
sys.path.insert(0,'/tmp/k/w/c7'); from lib import parse
C=collections.Counter(); seen=set()
def cl(n): return re.sub(r'[~{}_^ ]','',n).upper()
for lib in sys.argv[1:]:
    r=parse('/usr/share/kicad/symbols/%s.kicad_sym'%lib)
    for v in (r.values() if isinstance(r,dict) else r):
        key=tuple(v['pins'])
        if key in seen: continue
        seen.add(key)
        for t,n,no in v['pins']:
            if t not in ('output','power_out','tri_state','open_collector') or re.search('GND|VSS|FAULT|PG|FLG|STAT|REF|VCC|VDD|REG',cl(n)): continue
            L=['U1|SOIC-8|X100']
            for t2,n2,no2 in v['pins']:
                c=cl(n2); net='N_'+no2
                if no2==no or (n2==n and t2==t): net='XOUT'
                elif re.search('GND|^VSS|^EP$|^PAD$',c): net='GND'
                elif re.fullmatch('V?(ADJ|FB)[0-9]?|SENSE|SNS',c): net='FB'
                elif t2=='power_in': net='+24V'
                L.append(f'.{no2}|{n2}|{t2}|{net}')
            L+=['R1|R_0402|10k','.1||passive|XOUT','.2||passive|FB','R2|R_0402|10k','.1||passive|FB','.2||passive|GND']
            L+=['D1|D_SMA|SS34','.1|K|passive|XOUT','.2|A|passive|GND','L1|L_4x4|10u','.1||passive|XOUT','.2||passive|LOAD','C1|C_0805|10u','.1||passive|LOAD','.2||passive|GND','C2|C_0805|10u','.1||passive|+24V','.2||passive|GND']
            open('/tmp/k/w/c9/ls.t','w').write('\n'.join(L)+'\n')
            o=subprocess.run(['/tmp/k/w/ov3/show','/tmp/k/w/c9/ls.t'],capture_output=True,text=True).stdout
            m=[l for l in o.splitlines() if re.match(r'\??converter',l)]
            k='none' if not m else 'possible' if m[0][0]=='?' else 'CERTAIN'
            C[(lib,k)]+=1
            if k=='CERTAIN': print(lib,v.get('name'),n,'|',v['desc'][:70],'|',' '.join(p[1] for p in v['pins'])[:160])
print(C)
