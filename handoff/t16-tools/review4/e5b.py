from lib import *
smd=lambda n,num,l:f'(pad "{num}" smd rect (at 0 0) (size 0.6 0.6) (layers "{l}") (net "{n}"))'
two=fp(2,2,smd('A',1,'F.Cu'))+fp(8,2,smd('A',1,'F.Cu'))
c={'pad':rect(0,0,20,14)+two+fp(-3,-3,'(pad "1" smd custom (at 0 0) (size 0.5 0.5) (layers "F.Cu") (net "A") (options (clearance outline) (anchor circle)) (primitives (gr_poly (pts (xy -2140 2140) (xy 2140 -2130) (xy 2140 2140)) (width 0) (fill yes))))'),
'draw':rect(0,0,20,14)+two+'(gr_poly (pts (xy -2140 2140) (xy 2140 -2130) (xy 2140 2140)) (stroke (width 0) (type solid)) (fill yes) (layer "F.Cu"))'+fp(1900,1900,smd('B',1,'F.Cu')),
'out':'(gr_poly (pts (xy -999 999) (xy 999 -999) (xy 999 999)) (stroke (width 0.1) (type solid)) (fill no) (layer "Edge.Cuts"))'+two+fp(2100,2140,smd('A',1,'F.Cu')),
'out2':'(gr_poly (pts (xy -999 -999) (xy 999 999) (xy -999 999)) (stroke (width 0.1) (type solid)) (fill no) (layer "Edge.Cuts"))'+two+fp(-2147,2147,smd('A',1,'F.Cu'))+fp(2147,-2147,smd('A',1,'F.Cu')),
}
for k,b in c.items():
    p=write('e5',b); print('==',k); print('\n'.join(x[:300] for x in tool('count',p,exe='/tmp/w5/n/tools').split('\n') if 'runtime' in x or 'REF' in x or 'conn' in x ))
