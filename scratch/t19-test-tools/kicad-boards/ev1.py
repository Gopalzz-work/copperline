from ev import *
a,z=map(int,sys.argv[1:3])
for i in range(a,z+1):
  for b in('r%d.kicad_pcb'%i,None):
    j=chk('or_%d'%i,b);f=fails(j)
    if f:print(i,'board' if b else 'noboard',f)
    if b:
      n=nc(j)
      if n:print(i,'NC',n)
