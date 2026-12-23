from lib import *
A=lambda x:f'(pad "1" thru_hole rect (at 0 0) (size 4 1) (drill 0.6) {x} (layers "*.Cu" "*.Mask") (net "A"))'
for x in ('','(backdrill (size 1.2) (layers "B.Cu" "In2.Cu"))','(backdrill (size 1.2) (layers "B.Cu" "In1.Cu"))'):
    b=rect(0,0,20,14)+fp(10,7,A(x))
    for l in ('F.Cu','In1.Cu','In2.Cu','B.Cu'): b+=f'(segment (start 11.5 3) (end 11.5 11) (width 0.2) (layer "{l}") (net "B"))\n'
    p=write('e8',b,None,L4); print(x); d=drc(p); print([ (v['type'],[i['description'] for i in v['items']]) for v in d['violations'] if v['type'] in('shorting_items','clearance')])
