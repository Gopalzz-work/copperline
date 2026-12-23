import os
ang=float(os.environ.get('ANG','45'))
start(40,30,95,140)
f=fp('J1',120,115)
for p in range(6): smd(f,p+1,120-2.5+p*1.0,115,'N%d'%p,.6,1.6,(0,.55))
f.SetOrientationDegrees(ang)
for i,(x,y) in enumerate(((107,107),(131,122))):
  t=fp('TP%d'%(i+1),x,y);q=smd(t,1,x,y,'T%d'%i,1.0,1.0);q.SetShape(PAD_SHAPE_CIRCLE)
