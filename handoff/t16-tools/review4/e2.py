from lib import *
smd=lambda n,num,l:f'(pad "{num}" smd rect (at 0 0) (size 0.6 0.6) (layers "{l}") (net "{n}"))'
cp=lambda n,prims:f'(pad "1" smd custom (at 0 0) (size 1 1) (layers "F.Cu") (net "{n}") (options (clearance outline) (anchor rect)) (primitives {prims}))'
A='(gr_poly (pts (xy -3 -2.5) (xy -2 -2.5) (xy -2 2.5) (xy -3 2.5)) (width 0) (fill yes)) (gr_line (start -2.5 0) (end 0 0) (width 0.4)) (gr_poly (pts (xy 2 -1) (xy 3 -1) (xy 3 1) (xy 2 1)) (width 0) (fill yes)) (gr_line (start 0 0) (end 2.5 0) (width 0.4))'
U='(gr_poly (pts (xy -3 -2) (xy -2 -2) (xy -2 1) (xy 2 1) (xy 2 -2) (xy 3 -2) (xy 3 2) (xy -3 2)) (width 0) (fill yes)) (gr_line (start 0 0) (end 0 1.5) (width 0.4))'
for nm,P in(('multi',A),('u',U)):
  for net in ('B','A'):
    b=rect(0,0,20,14)+fp(10,7,cp(net,P))+fp(2,7,smd('A',1,'F.Cu'))+fp(18,7,smd('A',1,'F.Cu'))+fp(10,1.5 if nm!='u' else 5.8,smd('A' if nm=='u' else 'C',1,'F.Cu'))+fp(2,12,smd('C',1,'F.Cu'))
    p=write(f'e2_{nm}{net}',b)
    print(nm,net);show(drc(p))
    o,r=route(nm+net,p)
    if o: show(drc(o))
