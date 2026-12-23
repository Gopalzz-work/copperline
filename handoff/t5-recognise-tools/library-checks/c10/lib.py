# low-side switch test for each KiCad transistor with a driver source pin
import re,subprocess,sys
sys.path.insert(0,'..')
from pins import parse
S=parse('/usr/share/kicad/symbols/Transistor_FET.kicad_sym')
s=open('/usr/share/kicad/symbols/Transistor_FET.kicad_sym').read()
done=set()
for n,(e,p) in S.items():
    pins=p or S.get(e,(0,[]))[1]
    names={a for a,b,t in pins}
    if not names&{'DS','SS','KS','S1'} or ('G' not in names): continue
    m=re.search(r'\n\t\(symbol "%s"(.*?)(?=\n\t\(symbol "|\Z)'%re.escape(n),s,re.S)
    f=re.search(r'"Footprint" "([^"]*)"',m.group(1)).group(1)
    if f in done or ':' not in f: continue
    done.add(f)
    ks=(names&{'DS','SS','KS'} or {'S1'}).pop()
    t="U1|SOIC-8|UCC27511\n.1|VDD|power_in|+12V\n.4|GND|power_in|GND\n.5|OUTL|output|OL\n.8|OUTH|output|G\n.6|IN+|input|PWM\n"
    t+=f"Q1|{f}|{n}\n"
    for a,b,ty in pins: t+=f".{b}|{a}|{ty}|{'G' if a=='G' else 'GND' if a==ks else 'DR' if a=='D' else 'PGND'}\n"
    t+="C3|C|1u\n.1||passive|+12V\n.2||passive|GND\nR3|R|0\n.1||passive|PGND\n.2||passive|GND\nR9|R|10k\n.1||passive|DR\n.2||passive|+12V\n"
    open('/tmp/k/review16/scratch/n/x.txt','w').write(t)
    subprocess.run(['python3','../t2pcb.py','x.txt','x.kicad_pcb'],check=True)
    r=subprocess.run(['../show','x.kicad_pcb'],capture_output=True,text=True).stdout
    l=re.findall(r'gate_driver.*?\n +switching.loop_length: (.*)',r)
    want=[b for a,b,t2 in pins if a==ks]
    print(n,f.split(':')[1],'driver source pad',want,'->',l or r[:200])
