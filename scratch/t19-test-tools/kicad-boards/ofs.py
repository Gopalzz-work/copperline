import glob,re,collections
res=collections.defaultdict(list)
for f in glob.glob('/usr/share/kicad/footprints/*/*.kicad_mod'):
    t=open(f).read()
    if '(offset' not in t: continue
    # split pads
    i=0;n=o=0;ty=set();offs=set()
    for m in re.finditer(r'\(pad "([^"]*)" (\w+) (\w+)',t):
        d=0;k=m.start()
        while True:
            c=t[k]
            if c=='(':d+=1
            if c==')':
                d-=1
                if d==0:break
            k+=1
        p=t[m.start():k];
        if not m[1]: continue
        n+=1
        q=re.search(r'\(offset ([-\d.]+) ([-\d.]+)\)',p)
        if q and (abs(float(q[1]))>.003 or abs(float(q[2]))>.003):o+=1;ty.add(m[2]);offs.add((q[1],q[2]))
    if o: res[(tuple(sorted(ty)),'most' if 2*o>n else 'few')].append((f.split('footprints/')[1],o,n,sorted(offs)[:4]))
for k,v in res.items():
    print(k,len(v))
    for x in v[:25 if 'smd' in k[0] else 4]:print('   ',x)
