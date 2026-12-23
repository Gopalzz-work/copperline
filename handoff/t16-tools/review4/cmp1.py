import sys; src=open('/tmp/w5/n/geo3.py').read().split("CU=['F.Cu'")[0]
sys.argv=['x','0','0']; exec(src)
def look(f,ref,L='F.Cu'):
    p=f'/tmp/w5/n/t/g/{f}.kicad_pcb'; bd=pcbnew.LoadBoard(p); pd=bd.FindFootprintByReference(ref).Pads()[0]; li=['F.Cu','In1.Cu','In2.Cu','B.Cu'].index(L); lid=bd.GetLayerID(L)
    s=pcbnew.SHAPE_POLY_SET(); pd.TransformShapeToPolygon(s,lid,0,500,pcbnew.ERROR_INSIDE); k=poly(s)
    r=tool('job',p,ex={'V':'1','G':'1'}); job=[]
    for m in re.finditer(r"cu (\d+) layers (\w+) hole (\d) w (\d+) pts(.*)",r):
        g=shp(int(m[4]),[tuple(map(int,q.split(','))) for q in m[5].split()])
        if int(m[2],16)>>li&1 and g.distance(Point(pd.GetPosition().x,pd.GetPosition().y))<8e6: job.append(g)
    j=unary_union(job)
    print(f,ref,'kicad-job',k.difference(j.buffer(2500)).area/1e12,'job-kicad',j.difference(k.buffer(12000)).area/1e12,k.geom_type,j.geom_type, 'holes', len(k.interiors) if k.geom_type=='Polygon' else '', 'KiCad outlines',s.OutlineCount())
    e=k.difference(j.buffer(2500)); 
    if not e.is_empty: print('   where',[round(v/1e6,3) for v in e.bounds],'pad',pd.GetPosition())
    e=j.difference(k.buffer(12000)); 
    if not e.is_empty: print('   more',[round(v/1e6,3) for v in e.bounds])
look('g13_3','U54','In1.Cu')
for a in(('g13_2','U47'),('g12_10','U170'),('g11_14','U227'),('g13_3','U60')): look(*a)
