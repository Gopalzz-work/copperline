import glob,re
n=0
for f in glob.glob('/usr/share/kicad/footprints/*/*.kicad_mod'):
  t=open(f,errors='replace').read()
  for p in re.split(r'\n\t\(pad ',t)[1:]:
    m=re.search(r'\(offset ([-\d.]+) ([-\d.]+)\)',p)
    if not m: continue
    s=re.search(r'\(size ([\d.]+) ([\d.]+)\)',p)
    ox,oy=map(float,m.groups());sx,sy=map(float,s.groups())
    if abs(ox)>sx/2+1e-6 or abs(oy)>sy/2+1e-6: n+=1;print(f.split('/')[-1],p[:40].replace('\n',' '),ox,oy,sx,sy) if n<15 else 0
print(n)
