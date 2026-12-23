# compare counts per net: job (via tool 'route' open) vs KiCad
from lib import *
import rnd,re
p=sys.argv[1]; d=drc(p); 
for v in d['unconnected_items']: print('UN',[(i['description'],i['pos']) for i in v['items']])
