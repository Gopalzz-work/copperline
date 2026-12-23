import sys,re,subprocess,collections
sys.path.insert(0,'/tmp/k/w/c7'); from lib import parse
SHOW='/tmp/k/w/ov3/show'
def main(libs):
    seen=set(); res=collections.Counter()
    for lib in libs:
        for n,v in parse(f'/usr/share/kicad/symbols/{lib}.kicad_sym').items():
            key=tuple(v['pins'])
            if key in seen or not key: continue
            seen.add(key); P=[];M=[];L=[]
            for t,nm,no in v['pins']:
                c=re.sub(r'[~{}_^ ]','',nm).upper(); net='N_'+no
                if re.search(r'GND|^VSS$|^V-$|^EP|PAD',c): net='GND'
                elif re.fullmatch(r'(V?IN|RS|VSENSE|SENSE|S|ISENSE|CS|IS)\d?(\+|P)|\+IN|IN\+\d?|VIN\+|INP|\+',c): net='+24V';P.append(no)
                elif re.fullmatch(r'(V?IN|RS|VSENSE|SENSE|S|ISENSE|CS|IS)\d?(-|N|M)|-IN|IN-\d?|VIN-|INN|-',c): net='LOAD';M.append(no)
                elif re.fullmatch(r'VS|V\+|VCC|VDD|VS\+',c): net='+3V3'
                L.append(f'.{no}|{nm}|{t}|{net}')
            if not P or not M: res['no pins']+=1; continue
            out=['U1|SOIC-8|X100|s1|0|0|0']+L+['R1|R_2512|5m','.1||passive|+24V','.2||passive|LOAD','C1|C_0603|1u','.1||passive|+3V3','.2||passive|GND','J1|Conn|X','.1|P|passive|+24V','.2|P|passive|LOAD']
            open('/tmp/k/w/c7/t.txt','w').write('\n'.join(out)+'\n')
            o=subprocess.run([SHOW,'/tmp/k/w/c7/t.txt'],capture_output=True,text=True).stdout
            l=[x for x in o.splitlines() if 'sense.off_pad' in x]
            ok=False
            if len(l)==1:
                p=re.findall(r'V:U1\.(\w+)',l[0]); ok=len(p)==2 and p[0] in P and p[1] in M
            multi=len(P)>1
            res[('multi ' if multi else '')+('ok' if ok else 'bad')]+=1
            if not ok: print(n,'|',v['desc'][:60],'|',' '.join(f'{c}={a}' for t,a,c in v['pins'])[:240],'||',l[:2],[x for x in o.splitlines() if 'sense_res' in x][:1])
    print(res)
main(sys.argv[1:])
