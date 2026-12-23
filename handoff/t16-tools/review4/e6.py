from lib import *
smd=lambda n,num,l:f'(pad "{num}" smd rect (at 0 0) (size 1 1) (layers "{l}") (net "{n}"))'
td='(zone (net "A") (layer "F.Cu") (uuid "11111111-0000-4000-8000-000000000001") (name "$teardrop_padvia$") (hatch full 0.1) (priority 30000) (attr (teardrop (type padvia))) (connect_pads yes (clearance 0)) (min_thickness 0.0254) (filled_areas_thickness no) (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5) (island_removal_mode 1) (island_area_min 10)) (polygon (pts (xy 7 6.9) (xy 5.5 6.5) (xy 5 7) (xy 5.5 7.5) (xy 7 7.1))) (filled_polygon (layer "F.Cu") (pts (xy 7 6.9) (xy 5.5 6.5) (xy 5 7) (xy 5.5 7.5) (xy 7 7.1))))\n'
def nt(x,y,X,Y): return f'(zone (net 0) (net_name "") (layers "F.Cu" "B.Cu") (hatch edge 0.5) (connect_pads (clearance 0)) (min_thickness 0.25) (keepout (tracks not_allowed) (vias not_allowed) (pads allowed) (copperpour allowed) (footprints allowed)) (fill (thermal_gap 0.5) (thermal_bridge_width 0.5)) (polygon (pts (xy {x} {y}) (xy {X} {y}) (xy {X} {Y}) (xy {x} {Y}))))\n'
b=rect(0,0,20,14)+fp(5,7,smd('A',1,'F.Cu'))+fp(1.5,7,smd('A',1,'F.Cu'))+fp(6.4,3,smd('B',1,'F.Cu'))+fp(6.4,11,smd('B',1,'F.Cu'))+nt(7.1,6,19.9,8)
b+='(segment (start 5 7) (end 8 7) (width 0.2) (layer "F.Cu") (net "A"))'
b=b.replace('(end 8 7)','(end 7 7)')+td
p=write('e6',b); show(drc(p)); show(drc(p,False))
o,r=route('td',p)
print(open(o).read()[-900:]); print('no refill');show(drc(o,False)); print('refill');show(drc(o))
