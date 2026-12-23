import glob,re
from collections import Counter
c=Counter()
for f in glob.glob('/usr/share/kicad/footprints/*/*.kicad_mod'):
  t=open(f,errors='replace').read();o=set();k=0;tot=0
  hole=re.search(r'\(drill [\d(o]',t) is not None and 'thru_hole' in t
  for p in re.split(r'\n\t\(pad ',t)[1:]:
    tot+=1
    m=re.search(r'\(offset ([-\d.]+) ([-\d.]+)\)',p)
    if m and ' smd ' in p[:30] and 'F.Cu' in p:
      a=re.search(r'\(at [-\d.]+ [-\d.]+ ?([-\d.]*)\)',p).group(1);o.add((m.groups(),a));k+=1
  if o and not hole: c['/'.join(f.split('/')[-2:])]=(k,tot,sorted(o)[:4])
print(len(c))
for k,v in list(c.items())[:40]:print(k,v)
