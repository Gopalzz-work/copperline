from lib import *
exec(open('e1.py').read().split('for h2h in')[0].split('import *')[1])
for size,drill,h2h in((1.0,0.9,0.5),(0.8,0.7,0.5),(1.2,1.0,0.6)):
    y=3+0.3+0.24+size/2
    pt=fp(6,y,f'(pad "1" thru_hole circle (at 0 0) (size {size} {size}) (drill {drill}) (layers "*.Cu" "*.Mask") (net "N"))')
    p=write('e1b',base+pt,pro({"min_hole_to_hole":h2h,"min_hole_clearance":0.25}))
    o,r=route(f'{size} {drill} {h2h}',p); 
    if o: show(drc(o))
