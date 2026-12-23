from lib import *
p=sys.argv[1]
o,r=route('raw',p,{'RAW':'1'},pr=False); print(r[-400:]); show(drc(p),False); show(drc(o))
