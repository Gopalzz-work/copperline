# usage: python3 -I export.py board.kicad_pcb out.txt
# Writes all copper of an imported board as plain text, in nm:
#   N net-number name          O/P layer net count x y ...   (O = board outline)
#   T layer net x1 y1 x2 y2 w  V top bottom net x y drill
#   A layer net part-pad count x y ...   (pad area)   H net part-pad x y drill
import pcbnew, sys
b = pcbnew.LoadBoard(sys.argv[1])
out = open(sys.argv[2], "w")
index = {l: i for i, l in enumerate(b.GetEnabledLayers().CuStack())}
nets = {}
def net(o):
    n = o.GetNetname() or "none"
    if n not in nets:
        nets[n] = len(nets)
        out.write("N %d %s\n" % (nets[n], n.replace(" ", "_")))
    return nets[n]
def polys(p, head):
    p = pcbnew.SHAPE_POLY_SET(p)
    p.Fracture()
    for i in range(p.OutlineCount()):
        c = p.Outline(i)
        pts = [(c.CPoint(k).x, c.CPoint(k).y) for k in range(c.PointCount())]
        if len(pts) > 2:
            out.write("%s %d %s\n" % (head, len(pts), " ".join("%d %d" % q for q in pts)))
edge = pcbnew.SHAPE_POLY_SET()
b.GetBoardPolygonOutlines(edge, False)
polys(edge, "O 32 0")
for z in b.Zones():
    if z.GetIsRuleArea():
        continue
    for l in z.GetLayerSet().Seq():
        if l in index and z.GetNetname():
            polys(z.GetFilledPolysList(l), "P %d %d" % (index[l], net(z)))
for t in b.GetTracks():
    if t.GetClass() == "PCB_VIA":
        p = t.GetPosition()
        out.write("V %d %d %d %d %d %d\n" % (index[t.TopLayer()], index[t.BottomLayer()], net(t), p.x, p.y, t.GetDrillValue()))
        for l, i in index.items():
            if t.IsOnLayer(l):
                out.write("D %d %d %d %d %d\n" % (i, net(t), p.x, p.y, t.GetWidth(l)))
    elif t.GetClass() == "PCB_TRACK" and t.GetLayer() in index:
        out.write("T %d %d %d %d %d %d %d\n" % (index[t.GetLayer()], net(t), t.GetStart().x, t.GetStart().y, t.GetEnd().x, t.GetEnd().y, t.GetWidth()))
    elif t.GetLayer() in index:
        print("not exported:", t.GetClass())
for f in b.GetFootprints():
    for p in f.Pads():
        name = "%s.%s" % (f.GetReference(), p.GetNumber() or "-")
        for l, i in index.items():
            if p.IsOnLayer(l) and p.GetAttribute() != pcbnew.PAD_ATTRIB_NPTH:
                s = pcbnew.SHAPE_POLY_SET()
                p.TransformShapeToPolygon(s, l, 0, 5000, pcbnew.ERROR_INSIDE)
                polys(s, "A %d %d %s" % (i, net(p), name))
        if p.GetDrillSize().x and p.GetAttribute() != pcbnew.PAD_ATTRIB_NPTH:
            q = p.GetPosition()
            out.write("H %d %s %d %d %d\n" % (net(p), name, q.x, q.y, p.GetDrillSize().x))
