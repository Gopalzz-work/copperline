from lib import *
import pcbnew,math,random
R=random.Random(5); b=rect(-300,-300,300,300); S=[]
for i in range(600):
    cx,cy=R.uniform(-200,200),R.uniform(-200,200); r=R.uniform(.5,20); a0=R.uniform(0,360); sw=R.choice([-1,1])*R.uniform(5,355); f=.5 if i%2==0 else R.uniform(.05,.95)
    P=[(round(cx+r*math.cos(math.radians(a0+sw*t)),6),round(cy+r*math.sin(math.radians(a0+sw*t)),6)) for t in(0,f,1)]; S.append((P,abs(sw),f))
    b+='(gr_arc (start %s %s) (mid %s %s) (end %s %s) (stroke (width .2) (type solid)) (layer "F.Cu") (uuid "%08x-0000-4000-8000-000000000001"))\n'%(P[0]+P[1]+P[2]+(i,))
p=write('arc2',b); bd=pcbnew.LoadBoard(p); w=[0,0]; L=[]
for d in bd.GetDrawings():
    if d.GetLayer()!=pcbnew.F_Cu: continue
    i=int(d.m_Uuid.AsString()[:8],16); P,sw,f=S[i]; k=d.GetArcAngle().AsDegrees()
    if abs(k-sw)>.5: w[i%2]+=1; L.append((round(sw),round(f,2),round(k)))
print('true mid wrong',w[0],'other mid wrong',w[1],'of 300 each',L[:20])
