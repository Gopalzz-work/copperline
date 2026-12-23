import subprocess,sys,re
R='/tmp/k/review5/scratch/'
def load(p,sub=(),drop=(),add=''):
    out=[];skip=False
    for l in (open(R+p+'.txt').read() if p else '').splitlines():
        if not l.strip(): continue
        if not l.startswith(('.','=')): skip=l.split('|')[0] in drop
        if not skip: out.append(l)
    s='\n'.join(out)+('\n' if out else '')+add
    for a,b in sub:
        assert a in s,(p,a); s=s.replace(a,b)
    return s
UNNAMED='''U5|SOIC-8|DRV0053|s1|0|0|0
.1|VCC1|power_in|+3V3|0|0
.2|IN|input|P|0|1270
.4|GND1|power_in|GND|0|3810
.5|VCC2|power_in|VB|5400|3810
.6|OUT|output|OH|5400|2540
.8|VEE2|power_in|SW|5400|0
R1|R_0402|10
.1||passive|OH
.2||passive|G
Q1|PowerPAK_SO-8|N
.1|S|passive|SW
.4|G|input|G
.5|D|passive|+400V
J2|Conn|X
.1|P|passive|SW
.2|P|passive|+400V
C3|C_0402|1u
.1||passive|+3V3
.2||passive|GND
C4|C_0402|1u
.1||passive|VB
.2||passive|SW
'''
con=lambda r,a:r+'|Conn|X\n'+''.join('.%d|P|passive|%s\n'%(i+1,n) for i,n in enumerate(a))
CIRC=[
('buck-boost converter with a quiet supply pin before its input',load('d/tps63020',[('TPS63020','TPS0063')])),
('converter with two channels and one input',load('e/ltc3407',[('LTC3407','LTC0034'),('VIN_5','+5V')])),
('controller and a power stage in another IC',load('b/ctrldrv',[('TPS40k','TPS0040'),('CSD95490','CSD0095')])),
('controller and a driver in another IC',load('h/extdrv',[('UCD7','UCD0007'),('LM5109','LM0051')])),
('step-up converter with two outputs',load('b/boost2',[('LT1930','LT0019'),('MBR0530','SCHOTTKY')])),
('gate driver with one output for each direction',load('b/ucc27511',[('UCC27511','UCC0027'),('IRF','NMOS')])),
('two shunts in parallel',load('b/parshunt',[('IR2104','IR0021'),('INA181','INA0018')])),
('two monitors at one shunt',load('b/twomon',[('INA240','INA0024'),('INA301','INA0030')])),
('converter with four transistors in parallel',load('g/nine',[('LTC3833','LTC0038'),('B1100','SCHOTTKY')])),
('protection of a supply with twelve connector pins',con('J1',['+24V']*12+['GND']*8)+con('J2',['+24V','GND'])+'D1|D_SMC|SMCJ24A\n.1|K|passive|+24V\n.2|A|passive|GND\n'),
('crystal with two load capacitors at one pin',load('d/xtal',[('STM32','MCU')])),
('two capacitors at the same distance',load('b/symcap')),
('isolated gate driver with a floating side',load('h/ucc5320')),
('isolated gate driver beside a digital isolator',load('h/ucc5320_iso',[('MCU2','MCU')])),
('isolated gate driver for two transistors',load('c/ucc21520',[('C3M','SIC')])),
('shunt with four pins on four nets',load('b/kelvin',[('INA240','INA0024')],add='C1|C_1210|10u\n.1||passive|+24V\n.2||passive|GND\n')),
('shunt with four pins on two nets',load('b/kelvin2',[('INA240','INA0024')])),
('shunt with one pin for a sense line',open('/tmp/k/w/c6/k3.txt').read().replace('INA180','INA0018')),
('charger with four transistors',load('c/bq25703',[('BQ25703A','BQ0025')])),
('two isolators with one connector for both isolated sides',load('c/iso3')),
]
DEC=[
('a driver with two grounds and an unknown name is only possible',UNNAMED+load('h/iso_only')),
('a part of 1 mohm with four nets and no monitor is not a sense resistor','R1|R_Shunt|1m\n.1||passive|A\n.2||passive|B\n.3||passive|C\n.4||passive|GND\nU1|SOIC-8|MCU\n.1|PA0|bidirectional|B\n.2|PA1|bidirectional|C\n.3|VSS|power_in|GND\nC1|C_0402|1u\n.1||passive|A\n.2||passive|GND\n'),
]
def exp(b):
    open('/tmp/k/w/c6/t.txt','w').write(b)
    o=subprocess.run(['/tmp/k/w/show','/tmp/k/w/c6/t.txt'],capture_output=True,text=True).stdout
    return o,''.join(' '.join(l.split(' ')[:2])+';' for l in o.splitlines() if l and not l.startswith(' '))
def c(name,b,e):
    ls=[];cur=''
    for tok in b.splitlines():
        t=tok+'\\n'
        if len(cur)+len(t)>84: ls.append(cur);cur=''
        cur+=t
    ls.append(cur)
    es=[];cur=''
    for t in re.findall('[^;]*;',e):
        if len(cur)+len(t)>84: es.append(cur);cur=''
        cur+=t
    es.append(cur)
    return '    {"%s",\n'%name+'\n'.join('     "%s"'%x for x in ls)+',\n'+'\n'.join('     "%s"'%x for x in es)+'}'
def emit(L): return ',\n'.join(c(n,b,exp(b)[1]) for n,b in L)
if __name__=='__main__':
    for n,b in CIRC+DEC:
        o,e=exp(b); print('##',n,'\n  ',e)
        if n in dict(DEC): print(o)
