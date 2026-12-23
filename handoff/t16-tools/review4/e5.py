from lib import *
smd=lambda n,num,l:f'(pad "{num}" smd rect (at 0 0) (size 0.6 0.6) (layers "{l}") (net "{n}"))'
big=lambda net:f'(pad "1" smd custom (at 0 0) (size 0.5 0.5) (layers "F.Cu") (net "{net}") (options (clearance outline) (anchor circle)) (primitives (gr_poly (pts (xy -2140 -2140) (xy 2140 -2130) (xy 2140 2140) (xy -2140 2140)) (width 0) (fill yes))))'
two=fp(2,2,smd('A',1,'F.Cu'))+fp(8,2,smd('A',1,'F.Cu'))
cases={
 'bigpad':rect(0,0,20,14)+two+fp(10,7,big('B')),
 'farpad_bigout':rect(-900,-900,900,900)+two+fp(2146,-2146,smd('B',1,'F.Cu')),
 'fardraw':rect(0,0,20,14)+two+'(gr_poly (pts (xy -2140 -2140) (xy 2140 -2130) (xy 2140 2140) (xy -2140 2140)) (stroke (width 0) (type solid)) (fill yes) (layer "F.Cu"))',
 'farline':rect(0,0,20,14)+two+'(gr_line (start -2140 -2140) (end 2140 2100) (stroke (width 0.2) (type solid)) (layer "F.Cu"))',
 'fartrack':rect(0,0,20,14)+two+'(segment (start -2140 -2140) (end 2140 2100) (width 0.2) (layer "F.Cu") (net "A") (locked yes))(segment (start -2140 -2140) (end 2140 2100) (width 0.2) (layer "F.Cu") (net "B"))(via (at 2146 2146) (size 0.6) (drill 0.3) (layers "F.Cu" "B.Cu") (net "B"))',
 'farzone':rect(0,0,20,14)+two+'(zone (net "A") (layer "F.Cu") (hatch edge 0.5) (connect_pads (clearance 0.2)) (min_thickness 0.25) (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5)) (polygon (pts (xy -2140 -2140) (xy 2140 -2130) (xy 2140 2140) (xy -2140 2140))))',
 'fararc':rect(0,0,20,14)+two+'(arc (start -2140 -2140) (mid 2140 2100) (end 2140 -2140) (width 0.2) (layer "F.Cu") (net "A"))',
 'edgecurve':'(gr_curve (pts (xy -2140 -2140) (xy 2140 -2140) (xy 2140 2140) (xy -2140 2140)) (stroke (width 0.1) (type solid)) (layer "Edge.Cuts"))(gr_line (start -2140 2140) (end -2140 -2140) (stroke (width 0.1) (type solid)) (layer "Edge.Cuts"))'+two,
 'bigdrill':rect(0,0,20,14)+two+fp(5,5,'(pad "1" thru_hole oval (at 0 0 37) (size 2140 2140) (drill oval 2140 1 (offset 2140 2140)) (layers "*.Cu") (remove_unused_layers yes) (net "B"))'),
 'text':rect(0,0,20,14)+two+'(gr_text "%s" (at 5 5 33) (layer "F.Cu") (effects (font (size 200 200) (thickness 30))))'%('W'*50),
}
for k,b in cases.items():
    p=write('e5',b); print('==',k); print('\n'.join(x[:300] for x in tool('count',p,exe='/tmp/w5/n/tools').split('\n') if 'error' in x or 'REF' in x or 'conn' in x or '    #' in x))
