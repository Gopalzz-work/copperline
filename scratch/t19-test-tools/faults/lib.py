import pcbnew,math,random,sys
from pcbnew import *
mm=FromMM
def P(x,y): return VECTOR2I(int(round(x*1e6)),int(round(y*1e6)))
def base(w=60,h=60):
    b=BOARD();p=[(100,100),(100+w,100),(100+w,100+h),(100,100+h)]
    for i in range(4):
        s=PCB_SHAPE(b);s.SetShape(SHAPE_T_SEGMENT);s.SetStart(P(*p[i]));s.SetEnd(P(*p[(i+1)%4]));s.SetLayer(Edge_Cuts);s.SetWidth(mm(.05));b.Add(s)
    return b
def net(b,n):
    x=b.FindNet(n)
    if x:return x
    x=NETINFO_ITEM(b,n);b.Add(x);return x
