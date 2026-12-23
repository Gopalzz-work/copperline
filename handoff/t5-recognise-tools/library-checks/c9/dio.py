# Each diode of KiCad's libraries beside the switch of a step-up converter: D2 from SW to ground.
import re,subprocess,sys,collections
base=open('/tmp/k/review9/scratch/m/hss.txt').read()
out=collections.Counter()
for lib in ('Diode','Power_Protection'):
    s=open(f'/usr/share/kicad/symbols/{lib}.kicad_sym').read()
    for m in re.finditer(r'\n\t\(symbol "([^"]+)"(.*?)(?=\n\t\(symbol "|\Z)',s,re.S):
        n,b=m.group(1),m.group(2)
        d=re.search(r'"Description" "([^"]*)"',b); d=d.group(1) if d else ''
        pins=len(re.findall(r'\(number "',b))
        if '(extends' not in b and pins>3: continue
        z=bool(re.search(r'zener|TVS|transient|ESD|surge|suppress|protection|voltage regulator',d,re.I))
        t=base.replace('D1|D_SMB|B360A','D1|D_X|'+n)
        open('dio.t','w').write(t)
        r=subprocess.run(['../show','dio.t'],capture_output=True,text=True).stdout
        conv='converter' in r
        out[(z,conv)]+=1
        if z==conv: print(lib,n,'|',d[:90],'|', 'taken as the switch diode' if conv else 'NOT a switch diode')
print(out)
