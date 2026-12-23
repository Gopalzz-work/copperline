# real shorts: overlap of items whose file nets differ
import pcbnew,sys,re
exec(open('ring.py').read().split('for p,i,k')[0])
from shapely.ops import unary_union
for p in sys.argv[1:]:
    txt=open(p).read(); fn={}
    for m in re.finditer(r'\((?:segment|via|pad) (?:(?!\((?:segment|via|pad) ).)*?\(uuid "([^"]+)"\)',txt,re.S):
        n=re.search(r'\(net "([^"]*)"\)',m.group(0)); fn[m.group(1)]=n.group(1) if n else ''
    b=pcbnew.LoadBoard(p); it=[q for F in b.Footprints() for q in F.Pads()]+list(b.GetTracks()); n=0
    U=lambda q:q.m_Uuid.AsString()
    for i in range(len(it)):
        for k in range(i+1,len(it)):
            if fn.get(U(it[i]))==fn.get(U(it[k])): continue
            for l in (0,4,6,2):
                if it[i].IsOnLayer(l) and it[k].IsOnLayer(l) and it[i].GetBoundingBox().Intersects(it[k].GetBoundingBox()):
                    A=unary_union([x.buffer(0) for x in P(it[i],l)]);B=unary_union([x.buffer(0) for x in P(it[k],l)])
                    if A.distance(B)==0: print(p,l,U(it[i]),fn.get(U(it[i])),U(it[k]),fn.get(U(it[k])),A.intersection(B).area/1e12); n+=1
