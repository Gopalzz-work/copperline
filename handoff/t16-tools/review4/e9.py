from lib import *
def t(n,pad,tr,P=None,L=L2):
    b=rect(0,0,20,14)+fp(10,7,pad)+tr+fp(2,2,'(pad "1" smd rect (at 0 0) (size .5 .5) (layers "F.Cu") (net "B"))')
    p=write('e9',b,P,L); d=drc(p); print(n,[ (v['type'],v['description'][-40:],[i['description'] for i in v['items']]) for v in d['violations'] if v['type'] in('shorting_items','clearance','hole_clearance')])
trk=lambda x,l='F.Cu':f'(segment (start {x} 3) (end {x} 11) (width 0.2) (layer "{l}") (net "B"))\n(segment (start 2 2) (end {x} 3) (width 0.2) (layer "F.Cu") (net "B"))' 
# NPTH copper
t('npth .3 from copper','(pad "1" np_thru_hole rect (at 0 0) (size 3 2) (drill 0.5) (layers "*.Cu" "*.Mask"))',trk(11.9),pro({"min_hole_clearance":.6}))
t('npth .1 from copper','(pad "1" np_thru_hole rect (at 0 0) (size 3 2) (drill 0.5) (layers "*.Cu" "*.Mask"))',trk(11.7),pro({"min_hole_clearance":.6}))
bd=lambda a,b:f'(pad "1" thru_hole rect (at 0 0) (size 4 1) (drill 0.6) (backdrill (size 1.2) (layers "{a}" "{b}")) (layers "*.Cu" "*.Mask") (net "A"))'
for l in ('F.Cu','In1.Cu','In2.Cu','B.Cu'): t('backdrill '+l,bd('B.Cu','In2.Cu'),trk(12.15,l),None,L4)
