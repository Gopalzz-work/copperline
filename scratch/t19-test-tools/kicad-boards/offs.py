import glob,re
r=[]
for f in glob.glob('/usr/share/kicad/footprints/*/*.kicad_mod'):
  t=open(f,errors='replace').read();n=o=th=0
  for p in re.split(r'\n\t\(pad ',t)[1:]:
    if 'np_thru' in p[:40] or '.Cu' not in p: continue
    n+=1;h=re.search(r'\(offset -?[\d.]+ ',p) is not None;o+=h;th+=('thru_hole' in p[:40])
  if n and 2*o>=n:r.append((f.split('/')[-1],n,o,th))
print(len(r),sum(1 for x in r if x[3]))
for x in r[:60]:print(x)
