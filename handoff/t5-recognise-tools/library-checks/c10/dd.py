import sys,re,subprocess,collections
sys.path.insert(0,'/tmp/k/w/c7'); from lib import parse
SHOW='/tmp/k/w/ov3/show'
def cl(n): return re.sub(r'[~{}_^ ]','',n).upper()
def main(libs):
    seen=set(); res=collections.Counter(); names=collections.Counter()
    for lib in libs:
        for n,v in parse(f'/usr/share/kicad/symbols/{lib}.kicad_sym').items():
            key=tuple(v['pins'])
            if key in seen or not key: continue
            seen.add(key)
            hi=[];lo=[];oth=[];gnd=[];vs=[];L=[]
            for t,nm,no in v['pins']:
                c=cl(nm); net='N_'+no
                if re.search(r'GND|^VSS[A-C]?\d?$|^COM$|^EP|PAD|^VEE',c) : net='GND'; gnd.append(no)
                elif m:=re.fullmatch(r'(HO|HG|UG|UGATE|HGATE|TG|HIGHDR|HDRV|GH|HB?OUT)([A-D0-9]?)',c): net='GH'+m[2]; hi.append((no,m[2]))
                elif m:=re.fullmatch(r'(LO|LG|BG|LGATE|DL|LDRV|GL|LOWDR)([A-D0-9]?)',c): net='GL'+m[2]; lo.append((no,m[2]))
                elif m:=re.fullmatch(r'(VS|HS|SW|PH|PHASE|SH|VSW)([A-D0-9]?)',c): net='SW'+m[2]; vs.append((no,m[2]))
                elif t in('output','tri_state') and re.match('OUT|GATE|G$|VO|Q|DRV',c) and not re.search('FAULT|FLT',c): net='G_'+no; oth.append(no)
                elif re.fullmatch(r'VDD|VCC|VDDA?|VDRV|V\+|VS\+',c) : net='+12V'
                L.append(f'.{no}|{nm}|{t}|{net}')
            out=['U1|SOIC-8|X100|s1|0|0|0']+L; exp=[]
            chans=sorted({x for _,x in hi+lo})
            q=0
            for ch in chans:
                if any(x==ch for _,x in hi):
                    q+=1; out+=[f'Q{q}|TO-252|NMOS',f'.1|G|input|GH{ch}','.2|D|passive|+48V',f'.3|S|passive|SW{ch}']; exp.append((f'Q{q}.1',[a for a,x in vs if x==ch]))
                if any(x==ch for _,x in lo):
                    q+=1; out+=[f'Q{q}|TO-252|NMOS',f'.1|G|input|GL{ch}',f'.2|D|passive|SW{ch}','.3|S|passive|GND']; exp.append((f'Q{q}.1',gnd))
            for no in oth:
                q+=1; out+=[f'Q{q}|TO-252|NMOS',f'.1|G|input|G_{no}',f'.2|D|passive|D{q}','.3|S|passive|GND']; exp.append((f'Q{q}.1',gnd))
            if not exp: res['no output known']+=1; names[n]+=1; continue
            out+=[y for i,c in enumerate(chans) for y in (f'C{30+i}|C_0402|1n',f'.1||passive|SW{c}','.2||passive|GND')]+['C1|C_0805|10u','.1||passive|+12V','.2||passive|GND','C2|C_0805|10u','.1||passive|+48V','.2||passive|GND','J1|Conn|X']+[f'.{i+1}|P|passive|SW{c}' for i,c in enumerate(chans)]
            open('/tmp/k/w/c10/t.txt','w').write('\n'.join(out)+'\n')
            o=subprocess.run([SHOW,'/tmp/k/w/c10/t.txt'],capture_output=True,text=True).stdout
            if n in('LF2190N','LTC4440ES6'): open('/tmp/k/w/c10/'+n+'.txt','w').write('\n'.join(out)+'\n')
            bad=[]
            for g,ret in exp:
                l=[re.findall(r'S:(\w+\.\w+)',x) for x in o.splitlines() if 'switching.loop_length' in x and g in x]
                l=[x for x in l if x[0].startswith('U1')]
                if len(l)!=1: bad.append(f'{g} {len(l)} loops')
                elif ret and l[0][-1][3:] not in ret: bad.append(f'{g} {l[0]}')
            res['bad' if bad else 'ok']+=1
            if bad: print(n,'|',v['desc'][:70],'|',' '.join(f'{c}={a}' for t,a,c in v['pins'])[:300],'||',bad[:4],'MISSING',re.findall(r'MISSING (.*)',o)[:1])
    print(res,list(names))
main(sys.argv[1:])
