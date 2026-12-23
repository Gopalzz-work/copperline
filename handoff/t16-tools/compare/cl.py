import pcbnew,sys
exec(open('ring.py').read().split('for p,i,k')[0])
from shapely.ops import unary_union
for p in sys.argv[1:]:
    b=pcbnew.LoadBoard(p); b.BuildConnectivity(); c=b.GetConnectivity(); it=[q for F in b.Footprints() for q in F.Pads()]+list(b.GetTracks())
    for i in range(len(it)):
        for k in range(i+1,len(it)):
            for l in (0,4,6,2):
                if it[i].IsOnLayer(l) and it[k].IsOnLayer(l):
                    A=unary_union([x.buffer(0) for x in P(it[i],l)]);B=unary_union([x.buffer(0) for x in P(it[k],l)])
                    if A.distance(B)<6000: print(p,i,k,l,'d',A.distance(B),'area mm2',A.intersection(B).area/1e12,'KiCad',it[k].m_Uuid.AsString() in {z.m_Uuid.AsString() for z in c.GetConnectedItems(it[i])})
