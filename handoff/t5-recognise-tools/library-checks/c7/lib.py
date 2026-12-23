import re
def parse(path):
    s=open(path).read(); syms={}
    parts=re.split(r'\n\t\(symbol ',s)[1:]
    for p in parts:
        name=re.match(r'"([^"]+)"',p)[1]
        ext=re.search(r'\(extends "([^"]+)"',p)
        desc=re.search(r'\(property "Description" "([^"]*)"',p)
        fp=re.search(r'\(property "Footprint" "([^"]*)"',p)
        pins=[(m[1],m[3],m[4]) for m in re.finditer(r'\(pin (\w+) (\w+)(?:(?!\(pin ).)*?\(name "((?:[^"\\]|\\.)*)".*?\(number "([^"]*)"',p,re.S)]
        syms[name]=dict(ext=ext and ext[1],desc=desc[1] if desc else '',fp=fp[1] if fp else '',pins=[(t,n,no) for t,n,no in pins])
    for n,v in syms.items():
        if v['ext']:
            b=syms[v['ext']]; v['pins']=v['pins'] or b['pins']; v['desc']=v['desc'] or b['desc']; v['fp']=v['fp'] or b['fp']
    return syms
