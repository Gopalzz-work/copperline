import sys,re,subprocess,collections
sys.path.insert(0,'/tmp/k/w/c7'); from lib import parse
SHOW='/tmp/k/w/show'
def cl(n): return re.sub(r'[~{}_^ ]','',n).upper()
HI=r'(HO|HG|UG|UGATE|HGATE|TG|HDRV|GH|DRVH|DH|HIDRV|HDRV|PGATE|HSG)([A-D0-9]?)'
LO=r'(LO|LG|BG|LGATE|DL|LDRV|GL|DRVL|LODRV|NGATE|LSG)([A-D0-9]?)'
ONE=r'(GATE|DR|GDRV|DRV|OUT|EXT|GD|GDR|VG|NDRV|NDRIVE|OUTPUT|OUTA)'
def main(libs):
    seen=set(); res=collections.Counter()
    for lib in libs:
        for n,v in parse(f'/usr/share/kicad/symbols/{lib}.kicad_sym').items():
            key=tuple(v['pins'])
            if key in seen or not key: continue
            seen.add(key)
            N=[(t,cl(nm),nm,no) for t,nm,no in v['pins']]
            his=[c for _,c,_,_ in N if re.fullmatch(HI,c)]; los=[c for _,c,_,_ in N if re.fullmatch(LO,c)]
            ones=[c for t,c,_,_ in N if re.fullmatch(ONE,c) and t in('output','passive')]
            sync=his and los; 
            if not sync and not ones: res['no drive']+=1; continue
            sfx=re.fullmatch(LO,los[0])[2] if sync else ''
            hi=his[0] if sync else None; lo=los[0] if sync else ones[0]
            gnd=[];sen=[];L=[];fb=None;sw=[]
            for t,c,nm,no in N:
                net='N_'+no
                if re.search(r'GND|^VSS|^EP|^PAD|^COM$|^RTN',c): net='GND'; gnd.append(no)
                elif c==hi: net='GH'
                elif c==lo: net='GL'
                elif re.fullmatch(r'(SW|LX|PH|PHASE|HS|VS|SWN?)'+(sfx or '1?'),c) and sync: net='SW'; sw.append(no)
                elif re.fullmatch(r'V?FB[X]?1?|FEEDBACK|VFB|INV|ADJ|VSENSE|VOSENSE|FBK?',c) and not fb: net='FB'; fb=no
                elif re.fullmatch(r'CS1?|ISEN|ISENSE|SENSE1?|CS\+|SENSE\+|CSP|IS|ISNS|ISP',c) and not sen: net='CS'; sen.append(no)
                elif re.fullmatch(r'CSG|CS-|CSN|SENSE-|ISN',c): net='GND'; sen.append('-'+no)
                elif re.fullmatch(r'VIN|VDD|VCC|IN|VI|V\+',c) and t=='power_in': net='+24V'
                L.append(f'.{no}|{nm}|{t}|{net}')
            o=['U1|QFN-16|X100|s1|0|0|0']+L+['Q2|SO-8|N','.1|S|passive|CS','.4|G|input|GL','.5|D|passive|SW','R9|R_2512|10m','.1||passive|CS','.2||passive|GND']
            if sync: o+=['Q1|SO-8|N','.1|S|passive|SW','.4|G|input|GH','.5|D|passive|+24V','L1|L_1|6u','.1||passive|SW','.2||passive|VOUT']; want=['C1.1','Q1.5','Q1.1','Q2.5','Q2.1','R9.1','R9.2','C1.2']
            else: o+=['D1|D_SMB|SS34','.1|K|passive|VOUT','.2|A|passive|SW','L1|L_1|6u','.1||passive|+24V','.2||passive|SW']; want=['C2.1','D1.1','D1.2','Q2.5','Q2.1','R9.1','R9.2','C2.2']
            o+=['C1|C_0805|10u','.1||passive|+24V','.2||passive|GND','C2|C_0805|10u','.1||passive|VOUT','.2||passive|GND']
            o+=['C9|C_0402|1n','.1||passive|SW','.2||passive|GND']; 
            if fb: o+=['R1|R_0402|100k','.1||passive|VOUT','.2||passive|FB','R2|R_0402|10k','.1||passive|FB','.2||passive|GND']
            open('/tmp/k/w/c10/t2.txt','w').write('\n'.join(o)+'\n')
            out=subprocess.run([SHOW,'/tmp/k/w/c10/t2.txt'],capture_output=True,text=True).stdout
            lo_=[re.findall(r'S:(\w+\.\w+)',x) for x in out.splitlines() if 'switching.loop_length' in x]
            bad=[]
            if want not in lo_: bad.append(('conv',[x for x in lo_ if x[0][0]=='C']))
            g=[x for x in lo_ if 'Q2.4' in x]
            if len(g)!=1: bad.append(f'gate low {len(g)}')
            elif not (g[0][-1][:3]=='U1.' and g[0][-1][3:] in gnd): bad.append(('gate',g[0]))
            if sync:
                g=[x for x in lo_ if 'Q1.4' in x]
                if len(g)!=1: bad.append(f'gate high {len(g)}')
                elif sw and not g[0][-1][3:] in sw: bad.append(('gateh',g[0]))
            if fb and 'feedback_distance' not in out: bad.append('no fb')
            if not fb and 'feedback pin' not in out and 'feedback net' not in out: bad.append('fb silent')
            if sen and not re.search(r'sense.off_pad.*V:U1\.'+sen[0].strip('-'),out) : bad.append('sense '+sen[0])
            res['bad' if bad else 'ok']+=1
            if bad: print(n,'sync' if sync else 'one','|',' '.join(f'{c}={a}' for t,a,c in v['pins'])[:330],'||',bad,re.findall(r'MISSING (.*)',out)[:2])
    print(res)
main(sys.argv[1:])
