from lib import *
smd=lambda n,num,l:f'(pad "{num}" smd rect (at 0 0) (size 0.6 0.6) (layers "{l}") (net "{n}"))'
def nov(x,y,X,Y): return f'(zone (net 0) (net_name "") (layers "F.Cu" "B.Cu") (hatch edge 0.5) (connect_pads (clearance 0)) (min_thickness 0.25) (keepout (tracks allowed) (vias not_allowed) (pads allowed) (copperpour allowed) (footprints allowed)) (fill (thermal_gap 0.5) (thermal_bridge_width 0.5)) (polygon (pts (xy {x} {y}) (xy {X} {y}) (xy {X} {Y}) (xy {x} {Y}))))\n'
win=nov(-1,-1,5.45,7)+nov(6.55,-1,13,7)+nov(5.4,-1,6.6,2.45)+nov(5.4,3.55,6.6,7)
npth=fp(6,4.13,'(pad "" np_thru_hole circle (at 0 0) (size 1 1) (drill 1) (layers "*.Cu" "*.Mask"))')
pth=fp(6,3.98,'(pad "1" thru_hole circle (at 0 0) (size 0.8 0.8) (drill 0.5) (layers "*.Cu" "*.Mask") (net "N"))')
base=rect(0,0,12,6)+fp(1.5,3,smd('A',1,'F.Cu'))+fp(10.5,3,smd('A',1,'B.Cu'))+win
for h2h in (0.25,0.5,0.8):
  for kind,x in(('npth',npth),('pth',pth)):
    p=write(f'e1_{kind}_{h2h}',base+x,pro({"min_hole_to_hole":h2h,"min_hole_clearance":0.25}))
    o,r=route(kind+str(h2h),p)
    if o: show(drc(o))
