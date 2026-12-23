# gen.py spec.py out : spec uses helper funcs
from lib import *
import sys
b=None;N={}
def start(w=40,h=30,ox=None,oy=None,layers=2):
  global b,N
  b=base(w,h);N={}
  b.SetCopperLayerCount(layers)
  if ox is not None: b.GetDesignSettings().SetAuxOrigin(P(ox,oy))
def nn(n):
  if n not in N:N[n]=net(b,n)
  return N[n]
def fp(ref,x,y,smd=True,hide=False):
  f=FOOTPRINT(b);f.SetReference(ref);f.SetValue('v');f.SetFPID(LIB_ID('T','P'));f.SetPosition(P(x,y));f.Reference().SetVisible(False);f.Value().SetVisible(False)
  a=FP_SMD if smd else FP_THROUGH_HOLE
  if hide:a=FP_EXCLUDE_FROM_BOM|FP_EXCLUDE_FROM_POS_FILES
  f.SetAttributes(a);b.Add(f);return f
def smd(f,num,x,y,n,w=1,h=1.2,off=(0,0),back=False,paste=True):
  q=PAD(f);q.SetNumber(num);q.SetSize(VECTOR2I(mm(w),mm(h)));q.SetAttribute(PAD_ATTRIB_SMD);q.SetShape(PAD_SHAPE_RECT)
  ls=PAD.SMDMask()
  if back: ls=LSET.AllCuMask() if False else ls
  q.SetLayerSet(ls);q.SetPosition(P(x,y));q.SetOffset(VECTOR2I(mm(off[0]),mm(off[1])))
  if n:q.SetNet(nn(n))
  f.Add(q);return q
def tht(f,num,x,y,n,w=1.8,d=1.0,off=(0,0)):
  q=PAD(f);q.SetNumber(num);q.SetSize(VECTOR2I(mm(w),mm(w)));q.SetShape(PAD_SHAPE_CIRCLE);q.SetAttribute(PAD_ATTRIB_PTH);q.SetDrillSize(VECTOR2I(mm(d),mm(d)));q.SetLayerSet(PAD.PTHMask());q.SetPosition(P(x,y));q.SetOffset(VECTOR2I(mm(off[0]),mm(off[1])))
  if n:q.SetNet(nn(n))
  f.Add(q);return q
def npth(ref,x,y,d=3.2):
  f=fp(ref,x,y,hide=True);q=PAD(f);q.SetSize(VECTOR2I(mm(d),mm(d)));q.SetShape(PAD_SHAPE_CIRCLE);q.SetAttribute(PAD_ATTRIB_NPTH);q.SetDrillSize(VECTOR2I(mm(d),mm(d)));q.SetLayerSet(PAD.UnplatedHoleMask());q.SetPosition(P(x,y));f.Add(q)
def track(x1,y1,x2,y2,n,l=F_Cu,w=.25):
  t=PCB_TRACK(b);t.SetStart(P(x1,y1));t.SetEnd(P(x2,y2));t.SetWidth(mm(w));t.SetLayer(l);t.SetNet(nn(n));b.Add(t)
def via(x,y,n,d=.35,w=.7):
  t=PCB_VIA(b);t.SetPosition(P(x,y));t.SetWidth(mm(w));t.SetDrill(mm(d));t.SetNet(nn(n));b.Add(t)
def flip(f): f.Flip(f.GetPosition(),FLIP_DIRECTION_LEFT_RIGHT)
exec(open(sys.argv[1]).read())
b.BuildConnectivity()
SaveBoard(sys.argv[2],b)
