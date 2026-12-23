import sys,re,subprocess,collections
sys.path.insert(0,'/tmp/k/w/c7'); from lib import parse
SHOW='/tmp/k/w/ov3/show'
def cl(n): return re.sub(r'[~{}_^ ]','',n).upper()
def board(v):
    d=v['desc'].lower(); bb=re.search(r'buck.?boost|boost.?buck|step-?up.?/?(and )?.?step-?down',d); boost=not bb and re.search(r'boost|step.?up',d) and not re.search('buck|step.?down',d)
    nets={}; ins=set(); gnd=set(); sw={}
    swn=[c for t,n,c in v['pins'] if re.fullmatch(r'(SW|LX|PH|PHASE|VSW|SWITCH|VLX)[A-D0-9]?',cl(n))]
    lines=[]
    for t,n,no in v['pins']:
        c=cl(n); net='N_'+no
        if re.search(r'GND|^VSS|^EPAD$|^EP$|^PAD$|^RTN$|^VSSP',c): net='GND'; gnd.add(no)
        elif m:=re.fullmatch(r'(SW|LX|PH|PHASE|VSW|SWITCH|VLX)([A-D0-9]?)',c): net='SW'+m[2]; sw.setdefault(net,[]).append(no)
        elif m:=re.fullmatch(r'(V?FB|FEEDBACK|VOSENSE|VSENSE|INV|ADJ|FBK?)([A-D0-9]?)',c): net='FB'+m[2]
        elif re.fullmatch(r'[PA]?VIN[A-D0-9]?|IN|VI|INPUT|VINP|HV',c): net='+12V'; ins.add(no)
        elif re.fullmatch(r'VCC|VDD|VDRV|VCCD',c): net='+5V' if t=='power_in' and any(re.fullmatch(r'[PA]?VIN[A-D0-9]?|IN|VI|INPUT',cl(q)) for _,q,_ in v['pins']) else ('+12V' if t=='power_in' else 'VCC_INT'); (ins.add(no) if net=='+12V' else 0)
        elif re.fullmatch(r'VOUT|OUT|VO|OUTPUT|VOS|VOUTS?|VSNS|BIAS|SENSE',c): net='VOUT'
        elif re.fullmatch(r'NC|NU',c): net=''
        lines.append(f'.{no}|{n}|{t}|{net}')
    out=['U1|QFN-16|X100|s1|0|0|0']+lines
    if not sw: return None
    ks=sorted(sw)
    def cap(i,n): out.extend([f'C{i}|C_0805|10u',f'.1||passive|{n}','.2||passive|GND'])
    cap(1,'+12V'); cap(9,'+5V')
    fbs=sorted({l.split('|')[-1] for l in lines if l.split('|')[-1].startswith('FB')})
    if bb and len(ks)==2:
        out+=['L1|L_4x4|2u2',f'.1||passive|{ks[0]}',f'.2||passive|{ks[1]}']; cap(2,'VOUT'); exp='+12V'
        if fbs: out+=['R1|R_0402|100k','.1||passive|VOUT',f'.2||passive|{fbs[0]}','R2|R_0402|10k',f'.1||passive|{fbs[0]}','.2||passive|GND']
    else:
        for i,k in enumerate(ks):
            o='VOUT' if len(ks)==1 else f'VOUT{k[2:]}'
            if boost: out+=[f'L{i+1}|L_4x4|2u2','.1||passive|+12V',f'.2||passive|{k}',f'D{i+1}|D_SMA|SS34',f'.1|K|passive|{o}',f'.2|A|passive|{k}']
            else: out+=[f'L{i+1}|L_4x4|2u2',f'.1||passive|{k}',f'.2||passive|{o}']
            cap(20+i,o); f='FB'+k[2:]
            if f not in fbs and len(ks)==1 and fbs: f=fbs[0]
            if f in fbs: out+=[f'R{2*i+1}|R_0402|100k',f'.1||passive|{o}',f'.2||passive|{f}',f'R{2*i+2}|R_0402|10k',f'.1||passive|{f}','.2||passive|GND']
        if boost is None: boost=False
    return '\n'.join(out)+'\n',('bb' if bb and len(ks)==2 else 'boost' if boost else 'buck'),ins,gnd,ks
def main(libs):
    seen=set(); res=collections.Counter()
    for lib in libs:
        for n,v in parse(f'/usr/share/kicad/symbols/{lib}.kicad_sym').items():
            key=tuple(v['pins'])
            if key in seen or not key: continue
            seen.add(key); r=board(v)
            if not r: res['no switch pin']+=1; continue
            b,kind,ins,gnd,ks=r
            open('/tmp/k/w/c7/t.txt','w').write(b)
            o=subprocess.run([SHOW,'/tmp/k/w/c7/t.txt'],capture_output=True,text=True).stdout
            conv=[l for l in o.splitlines() if re.match(r'\??converter',l)]
            loops=[l for l in o.splitlines() if 'switching.loop_length' in l]
            bad=[]
            need=1 if kind=='bb' else len(ks)
            if len([l for l in conv if l[0]!='?'])!=need: bad.append(f'{len(conv)} converters of {need}')
            nl=2 if kind=='bb' else need
            if len(loops)!=nl: bad.append(f'{len(loops)} loops of {nl}')
            for l in loops:
                pads=re.findall(r'S:(\w+\.\w+)',l)
                if kind=='buck' and (pads[0]!='C1.1' or pads[1][3:] not in ins or pads[2][3:] not in gnd): bad.append('loop '+' '.join(pads))
                if kind=='boost' and not pads[0].startswith('C2'): bad.append('loop '+' '.join(pads))
            if any(x.startswith('FB') for x in re.findall(r'\|(FB\w*)\n',b)) and 'feedback_distance' not in o: bad.append('no feedback')
            res[kind,'bad' if bad else 'ok']+=1
            if bad: print(n,kind,'|',v['desc'][:60],'|',' '.join(f'{c}={a}' for t,a,c in v['pins'])[:260],'|',t_missing(conv),'|| ',bad[:3])
    print(res)
def t_missing(conv): return ';'.join(re.findall(r'MISSING (.*)','\n'.join(conv)))[:160]
main(sys.argv[1:])
