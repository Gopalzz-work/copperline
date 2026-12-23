from flt import *
import random
def show2(name,fn,ids):
  k=0
  for i in ids:
    fresh('../review13/or_%d'%i)
    try: fn(i)
    except (IndexError,OSError): continue
    b='../review13/r%d.kicad_pcb'%i
    j=chk(T,b);n=sel(j)
    if not n[0]:
      k+=1
      nh=[len([l for l in open(p) if l[:1]=='X']) for p in glob.glob('../review13/or_%d/*.drl'%i)]
      fc=[len(re.findall(r'D0[13]\*',open(p).read())) for p in sorted(glob.glob('../review13/or_%d/*_Cu*'%i))]
      if k<8: print(name,i,'holes',nh,'cu',fc,fails(j),nc(j))
show2('swap',swap,range(1,91));R.seed(5);show2('movepad',movepad,range(1,91));show2('nodrl',nodrl,range(1,91));show2('nonpth',nonpth,range(1,91));show2('rowswap',rowswap,range(1,91))
