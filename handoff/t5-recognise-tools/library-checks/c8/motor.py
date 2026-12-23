import sys,re,subprocess,collections
sys.path.insert(0,'/tmp/k/w/c7'); from lib import parse
SHOW='/tmp/k/w/show'
def cl(n): return re.sub(r'[~{}^ ]','',n).upper()
res=collections.Counter(); seen=set()
for lib in sys.argv[1:]:
    for n,v in parse(f'/usr/share/kicad/symbols/{lib}.kicad_sym').items():
        key=tuple(v['pins'])
        if key in seen or not key: continue
        seen.add(key); L=[];S=[];M=[]
        for t,nm,no in v['pins']:
            c=cl(nm); net='N_'+no
            if re.search(r'GND|^VSS|^EP|PAD',c) and 'SEN' not in c: net='GND'
            elif re.search(r'SEN|^RS|^CS|^LSS|^SP|^SN|^PGND',c) and t!='output' and not re.search('SENS_?DIS|CSN$|^SPI|CS$|SENSOR',c): net='S'+c.replace('_','').replace('+','P').replace('-','N'); S.append((no,net,nm))
            elif re.fullmatch(r'VM[AB]?|VS|VBB\d?|VCC\d?|VDD|VMOT|VMM?',c): net='+24V'
            L.append(f'.{no}|{nm}|{t}|{net}')
        if not S: res['no sense']+=1; continue
        nets=sorted({s[1] for s in S}); o=['U1|QFN-16|X100|s1|0|0|0']+L
        for i,k in enumerate(nets): o+=[f'R{i+1}|R_2512|0.1',f'.1||passive|{k}','.2||passive|GND']
        open('t.txt','w').write('\n'.join(o)+'\n')
        out=subprocess.run([SHOW,'t.txt'],capture_output=True,text=True).stdout; bad=[]
        for i,k in enumerate(nets):
            x=[re.findall(r'V:U1\.(\w+)',l) for l in out.splitlines() if 'sense.off_pad' in l and f'S:R{i+1}.1' in l]
            own=[s[0] for s in S if s[1]==k]
            if len(x)!=1: bad.append(f'{k}: {len(x)}')
            elif not x[0] or any(p not in own for p in x[0]): bad.append(f'{k}: {x[0]}')
        res['bad' if bad else 'ok']+=1
        if bad: print(n,'|',S,'||',bad)
print(res)
