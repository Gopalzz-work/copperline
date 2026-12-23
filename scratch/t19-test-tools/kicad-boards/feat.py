from lib import *
import sys,pcbnew
which=sys.argv[1]
def fp(b,ref,x,y,ls=(0,0)):
  f=FootprintLoad('/usr/share/kicad/footprints/Resistor_SMD.pretty','R_0603_1608Metric');f.SetReference(ref);f.SetPosition(P(x,y));b.Add(f);return f
noedge=which in('circ','rrect','poly','bez')
b=BOARD()
def edge(s): s.SetLayer(Edge_Cuts);s.SetWidth(mm(.05));b.Add(s)
if which=='circ':
  s=PCB_SHAPE(b);s.SetShape(SHAPE_T_CIRCLE);s.SetCenter(P(125,125));s.SetEnd(P(150,125));edge(s)
elif which=='rrect':
  s=PCB_SHAPE(b);s.SetShape(SHAPE_T_RECT);s.SetStart(P(100,100));s.SetEnd(P(150,150));s.SetCornerRadius(mm(4));edge(s)
elif which=='poly':
  s=PCB_SHAPE(b);s.SetShape(SHAPE_T_POLY);s.SetPolyPoints([P(100,100),P(150,100),P(155,125),P(150,150),P(100,150)]);edge(s)
elif which=='bez':
  p=[(100,100),(150,100),(150,150),(100,150)]
  for i in range(3):
    s=PCB_SHAPE(b);s.SetShape(SHAPE_T_SEGMENT);s.SetStart(P(*p[i]));s.SetEnd(P(*p[i+1]));edge(s)
  s=PCB_SHAPE(b);s.SetShape(SHAPE_T_BEZIER);s.SetStart(P(100,150));s.SetEnd(P(100,100));s.SetBezierC1(P(90,140));s.SetBezierC2(P(95,110));s.RebuildBezierToSegmentsPointsList(1000);edge(s)
else: b=base(50,50)
b.SetCopperLayerCount(4)
A,G=net(b,'A'),net(b,'GND')
r1=fp(b,'R1',115,115);r2=fp(b,'R2',125,115)
for r in(r1,r2):
  r.FindPadByNumber('1').SetNet(G);r.FindPadByNumber('2').SetNet(A)
def track(p,q,n,l=F_Cu,w=.25):
  t=PCB_TRACK(b);t.SetStart(p);t.SetEnd(q);t.SetWidth(mm(w));t.SetLayer(l);t.SetNet(n);b.Add(t)
def via(x,y,n):
  v=PCB_VIA(b);v.SetPosition(P(x,y));v.SetWidth(mm(.7));v.SetDrill(mm(.35));v.SetNet(n);b.Add(v);return v
p1,p2=r1.FindPadByNumber('2').GetPosition(),r2.FindPadByNumber('2').GetPosition()
m1=VECTOR2I(p1.x,mm(112));m2=VECTOR2I(p2.x,mm(112));track(p1,m1,A);track(m1,m2,A);track(m2,p2,A)
g1,g2=r1.FindPadByNumber('1').GetPosition(),r2.FindPadByNumber('1').GetPosition()
vs=[]
for g in(g1,g2):
  q=VECTOR2I(g.x,mm(118));track(g,q,G);vs.append(via(q.x/1e6,118,G))
track(VECTOR2I(g1.x,mm(118)),VECTOR2I(g2.x,mm(118)),G,B_Cu)
def zone(l,n,x1,y1,x2,y2,hatch=False,round_=False):
  z=ZONE(b);z.SetLayer(l);z.SetNet(n);o=z.Outline();o.NewOutline()
  for x,y in((x1,y1),(x2,y1),(x2,y2),(x1,y2)):o.Append(P(x,y))
  if hatch:z.SetFillMode(ZONE_FILL_MODE_HATCH_PATTERN);z.SetHatchThickness(mm(.3));z.SetHatchGap(mm(.8));z.SetHatchOrientation(EDA_ANGLE(30,DEGREES_T))
  z.SetMinThickness(mm(.2));b.Add(z);return z
def tht(name,shape=PAD_SHAPE_CIRCLE):
  f=FOOTPRINT(b);f.SetValue('v');f.SetReference('J1');f.SetPosition(P(130,130));f.SetAttributes(FP_THROUGH_HOLE);f.SetFPID(LIB_ID('T','P'))
  q=PAD(f);q.SetNumber('1');q.SetSize(VECTOR2I(mm(2),mm(1.7)));q.SetShape(shape);q.SetAttribute(PAD_ATTRIB_PTH);q.SetDrillSize(VECTOR2I(mm(.9),mm(.9)));q.SetLayerSet(PAD.PTHMask());q.SetPosition(P(130,130));q.SetNet(G);f.Add(q);b.Add(f);track(P(130,130),P(130,118),G,B_Cu);track(P(130,118),VECTOR2I(g2.x,mm(118)),G,B_Cu);return q
if which=='viaprot':
  v=vs[0];v.SetFrontTentingMode(TENTING_MODE_TENTED);v.SetBackTentingMode(TENTING_MODE_NOT_TENTED);v.SetCappingMode(CAPPING_MODE_CAPPED);v.SetFillingMode(FILLING_MODE_FILLED)
if which=='viaplug':
  v=vs[1];v.SetFrontPluggingMode(PLUGGING_MODE_PLUGGED);v.SetFrontCoveringMode(COVERING_MODE_COVERED)
if which=='zone': zone(In1_Cu,G,101,101,149,149);zone(B_Cu,G,101,101,149,149)
if which=='hatchzone': zone(B_Cu,G,101,101,149,149,True)
if which=='zonesF': zone(F_Cu,G,101,101,149,149)
if which=='stack':
  q=tht('x');q.SetSize(VECTOR2I(mm(2),mm(2)));ps=q.Padstack();ps.SetMode(PADSTACK.MODE_FRONT_INNER_BACK);
  q.SetSize(F_Cu,VECTOR2I(mm(2),mm(2)));q.SetSize(In1_Cu,VECTOR2I(mm(1.4),mm(1.4)));q.SetSize(B_Cu,VECTOR2I(mm(2.6),mm(2.6)));q.SetShape(B_Cu,PAD_SHAPE_RECTANGLE)
if which=='stackc':
  q=tht('x');ps=q.Padstack();ps.SetMode(PADSTACK.MODE_CUSTOM)
  for l,s in((F_Cu,2),(In1_Cu,1.4),(In2_Cu,1.5),(B_Cu,2.6)):q.SetSize(l,VECTOR2I(mm(s),mm(s)))
if which=='viastack':
  v=vs[0];v.Padstack().SetMode(PADSTACK.MODE_FRONT_INNER_BACK);v.SetWidth(F_Cu,mm(.7));v.SetWidth(In1_Cu,mm(.6));v.SetWidth(B_Cu,mm(1))
if which=='trap':
  q=tht('x',PAD_SHAPE_TRAPEZOID);q.SetDelta(VECTOR2I(0,mm(.5)))
if which=='chamf':
  q=tht('x',PAD_SHAPE_CHAMFERED_RECT);q.SetChamferRectRatio(.2);q.SetChamferPositions(9);q.SetRoundRectRadiusRatio(.1)
if which in('barS','barC'):
  c=PCB_BARCODE(b);c.SetText('HELLO');c.SetPosition(P(140,140));c.SetLayer(F_SilkS if which=='barS' else F_Cu);c.SetWidth(mm(6));c.SetHeight(mm(6))
  try:c.SetErrorCorrection(BARCODE_ECC_T_L)
  except Exception as e:print(e)
  c.AssembleBarcode();b.Add(c)
def text(s,x,y,l,ko=False):
  t=PCB_TEXT(b);t.SetText(s);t.SetPosition(P(x,y));t.SetLayer(l);t.SetTextSize(VECTOR2I(mm(1.5),mm(1.5)));t.SetTextThickness(mm(.2));t.SetIsKnockout(ko);b.Add(t);return t
if which=='koS':text('KNOCK',140,140,F_SilkS,True)
if which=='koC':text('KNOCK',140,140,F_Cu,True)
if which=='txtC':text('REV A',140,140,F_Cu)
if which=='txtM':text('REV A',140,140,F_Mask)
def shp(sh,l,fill=None,style=None,w=.2,r=0):
  s=PCB_SHAPE(b);s.SetShape(sh);s.SetStart(P(135,135));s.SetEnd(P(145,141));s.SetLayer(l);s.SetWidth(mm(w))
  if fill is not None:s.SetFillMode(fill)
  if style is not None:s.SetLineStyle(style)
  if r:s.SetCornerRadius(mm(r))
  b.Add(s)
if which=='hatS':shp(SHAPE_T_RECT,F_SilkS,FILL_T_CROSS_HATCH)
if which=='hatC':shp(SHAPE_T_RECT,F_Cu,FILL_T_CROSS_HATCH)
if which=='rrC':shp(SHAPE_T_RECT,F_Cu,FILL_T_FILLED_SHAPE,r=1)
if which=='rrCo':shp(SHAPE_T_RECT,F_Cu,FILL_T_NO_FILL,r=1)
if which=='dashS':shp(SHAPE_T_SEGMENT,F_SilkS,None,LineStyle_DASH)
if which=='dashC':shp(SHAPE_T_SEGMENT,F_Cu,None,LineStyle_DASHDOT)
if which=='cut':
  s=PCB_SHAPE(b);s.SetShape(SHAPE_T_CIRCLE);s.SetCenter(P(140,140));s.SetEnd(P(143,140));edge(s)
if which=='cutov':
  s=PCB_SHAPE(b);s.SetShape(SHAPE_T_RECT);s.SetStart(P(135,135));s.SetEnd(P(143,137));s.SetCornerRadius(mm(1));edge(s)
if which=='conn':
  f=FootprintLoad('/usr/share/kicad/footprints/Connector_USB.pretty','USB_C_Receptacle_HRO_TYPE-C-31-M-12');f.SetReference('J1');f.SetPosition(P(140,140));f.SetOrientationDegrees(33);b.Add(f)
if which=='qfn':
  f=FootprintLoad('/usr/share/kicad/footprints/Package_DFN_QFN.pretty','QFN-32-1EP_5x5mm_P0.5mm_EP3.45x3.45mm_ThermalVias');f.SetReference('U1');b.Add(f);f.SetPosition(P(138,138));f.SetOrientationDegrees(17)
  for q in f.Pads():
    if q.GetNumber()=='33':q.SetNet(G)
  z=zone(F_Cu,G,130,130,146,146);z.SetPadConnection(ZONE_CONNECTION_THERMAL)
  track(P(138,138),P(138,118),G,B_Cu);track(P(138,118),VECTOR2I(g2.x,mm(118)),G,B_Cu)
if which=='tear':
  for v in vs:
    v.GetTeardropParams().m_Enabled=True
  T=TEARDROP_MANAGER(b,None) if 'TEARDROP_MANAGER' in dir(pcbnew) else None
b.BuildConnectivity()
ZONE_FILLER(b).Fill(b.Zones())
SaveBoard(sys.argv[2],b)
