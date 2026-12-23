import sys; sys.path.insert(0,'/tmp/k/w/c6'); import gen,re
R='/tmp/k/review6/scratch/b/'
def ld(f,sub=(),drop=(),add=''):
    s=[];skip=False
    for l in open(R+f+'.txt').read().splitlines():
        if not l.strip(): continue
        if l[0] not in '.=': skip=l.split('|')[0] in drop
        if not skip: s.append(l)
    s='\n'.join(s)+'\n'+add
    for a,b in sub:
        assert a in s,(f,a); s=s.replace(a,b)
    return s
UC='''U1|SOIC-8|PWM0043
.1|COMP|passive|COMP
.2|VFB|input|FB
.3|ISENSE|input|CS
.4|RT/CT|passive|RTCT
.5|GND|power_in|GND
.6|OUTPUT|output|DRV
.7|VCC|power_in|+12V
.8|VREF|power_out|VREF
R5|R_0603|10
.1||passive|DRV
.2||passive|G1
Q1|SO-8|NMOS
.1|S|passive|SRC
.4|G|input|G1
.5|D|passive|SW
R3|R_2512|50m
.1||passive|SRC
.2||passive|GND
R6|R_0402|1k
.1||passive|SRC
.2||passive|CS
L1|L_10x10|47u
.1||passive|+12V
.2||passive|SW
D1|D_SMB|SCHOTTKY
.1|K|passive|+48V
.2|A|passive|SW
C1|C_1210|22u
.1||passive|+12V
.2||passive|GND
C2|C_1210|10u
.1||passive|+48V
.2||passive|GND
R1|R_0402|180k
.1||passive|+48V
.2||passive|FB
R2|R_0402|10k
.1||passive|FB
.2||passive|GND
'''
DIP='''U9|DIP-14|DC-DC 5V
.1|VIN-|power_in|GND|0|0|1500|1500
.7|NC|no_connect||0|15240|1500|1500
.8|0V|power_out|GNDISO|7620|15240|1500|1500
.9|VOUT+|power_out|+5V_ISO|7620|12700|1500|1500
.14|VIN+|power_in|+5V|7620|0|1500|1500
'''
LSS='''U1|HTSSOP-16-1EP|DRV0054
.1|IN1|input|M1
.2|IN2|input|M2
.8|LSS_12|passive|Net-(U1-LSS_12)
.10|OUT1|output|MA
.11|OUT2|output|MB
.12|VBB|power_in|+24V
.14|LSS_34|passive|Net-(U1-LSS_34)
.15|OUT3|output|MC
.16|OUT4|output|MD
.17|GND|power_in|GND
R1|R_2512|0.2
.1||passive|Net-(U1-LSS_12)
.2||passive|GND
R2|R_2512|0.2
.1||passive|Net-(U1-LSS_34)
.2||passive|GND
'''
LIN='''U1|SOT-23-5|AMP0061
.1|OUT|output|G1
.2|VSS|power_in|GND
.3|IN+|input|REFV
.4|IN-|input|FB
.5|VDD|power_in|+5V
Q1|SOT-223|NMOS
.1|G|input|G1
.2|D|passive|+5V
.3|S|passive|LOAD
R1|R_0402|10k
.1||passive|LOAD
.2||passive|FB
R2|R_0402|10k
.1||passive|FB
.2||passive|GND
'''
C=[
('dual motor driver with a shunt for each bridge',ld('drv_full',[('DRV8833PWP','DRV0033')])),
('motor driver with low-side pins for two shunts',LSS),
('buck controller with a shunt at the low transistor',ld('lm5116',[('LM5116','LM0016'),('Si7850','NMOS')])),
('buck-boost controller with four transistors and one shunt',ld('bb4',[('LTC3780','LTC0080')])),
('step-up controller without a pin on the switch net',ld('boostctl',[('LM3478','LM0078'),('Si4410','NMOS'),('SS34','SCHOTTKY')])),
('step-up controller with an output pin OUTPUT',UC),
('two converters beside a supply for the logic',ld('tps65217',[('TPS65217','TPS0017')])),
('converter with a known supply only for the logic',ld('tps65217',[('TPS65217','PMU0017'),('VIN_DCDC1|power_in','SUPA|passive'),('VIN_DCDC2|power_in','SUPB|passive'),('.10|SYS|power_out','.10|MAIN|passive'),('.4|BAT|power_in','.4|CELL|passive')],drop=())),
('converter in a radio with its own supply pin',ld('wb05',[('STM32WB05KZVx','MCU')])),
('isolated supply with four pins in one line',ld('mee',[('MEE1S0505SC','DC0505'),('Converter_DCDC_Murata_MEE1SxxxxSC_THT','Converter_DCDC_SIP4'),('STM32F103','MCU'),('AMS1117','LDO'),('MAX485','XCVR')])),
('isolated supply with its input at one end of the two rows',DIP+ld('mee',[('STM32F103','MCU'),('AMS1117','LDO'),('MAX485','XCVR'),('AMS','AMS')][:3],drop=('PS1',))),
('memory lane with another text before the pin names',ld('imx6',[('MCIMX6','SOC'),('MT41K','DDR3')])),
('memory lane without a mask',ld('imx6',[('MCIMX6','SOC'),('MT41K','DDR3'),('.B3|DRAM_DQM0|output|DDR3_DM0','.B3|NC|no_connect|'),('.E7|DML|input|DDR3_DM0\n','')])),
]
D=[
('a transistor against the wrong polarity before a filter is not a converter',ld('revpol',[('SQ4401','PMOS'),('BZT52C12','ZENER'),('SMBJ24A','TVS'),('AMS1117','LDO')])),
('a valve with a diode across its coil is not a converter',ld('solenoid',[('74LVC1G34','BUF'),('AO3400','NMOS'),('1N4007','DIODE')])),
('a coil between two pins of a radio is not a converter',ld('cc1000',[('CC1000','RF0010')])),
('a converter from analog to digital with two grounds is only possible',ld('adcsplit',[('PCM1808','ADC0008')])),
('a controller that replaces a diode is not a gate driver',ld('lm74700',[('LM74700','LM0070'),('SMBJ33CA','TVS'),('SQJ','NMOS')])),
('an amplifier that controls a transistor is not a gate driver',LIN),
]
if __name__=='__main__':
    if len(sys.argv)>1:
        for n,b in C+D:
            o,e=gen.exp(b); print('##',n,'\n  ',e); print('\n'.join(x for x in o.splitlines() if x[0]!=' '))
    else:
        p='/tmp/k/wt/engine/tests/recognise_cases.c'; s=open(p).read()
        for L,mark in ((C,'recognise_circuit_count'),(D,'recognise_decoy_count')):
            i=s.index(mark); j=s.rindex('\n};',0,i); s=s[:j]+',\n'+gen.emit(L)+s[j:]
        open(p,'w').write(s)
