import random,sys,uuid,json
pitch=float(sys.argv[1]); out=sys.argv[2]; cells=int(sys.argv[3]) if len(sys.argv)>3 else 10
random.seed(7); W=cells*10
o=[f'(kicad_pcb (version 20260206) (generator "pcbnew") (generator_version "10.0") (general (thickness 1.6)) (paper "A3") (layers (0 "F.Cu" signal) (2 "B.Cu" signal) (1 "F.Mask" user) (3 "B.Mask" user) (5 "F.SilkS" user) (25 "Edge.Cuts" user) (31 "F.CrtYd" user) (35 "F.Fab" user))\n(setup (pad_to_mask_clearance 0))\n(gr_rect (start 0 0) (end {W} {W}) (stroke (width 0.1) (type solid)) (fill no) (layer "Edge.Cuts") (uuid "{uuid.UUID(int=random.getrandbits(128))}"))']
u=lambda: str(uuid.UUID(int=random.getrandbits(128)))
n=0
def fp(x,y,pads):
    global n; n+=1
    o.append(f'(footprint "T:P{n}" (layer "F.Cu") (uuid "{u()}") (at {x:.4f} {y:.4f}) (property "Reference" "U{n}" (at 0 0 0) (layer "F.SilkS") (hide yes) (uuid "{u()}") (effects (font (size 1 1) (thickness 0.15)))) (attr smd)'+"".join(f'(pad "{i+1}" smd rect (at {a:.4f} {b:.4f}) (size {w:.4f} {h:.4f}) (layers "F.Cu" "F.Mask") (net "N{net}") (uuid "{u()}"))' for i,(a,b,w,h,net) in enumerate(pads))+')')
for cy in range(cells):
    for cx in range(cells):
        ox=cx*10+5+random.randrange(200)/1000; oy=cy*10+5; base=1000+5*(cy*cells+cx)
        p=[i%5 for i in range(20)]; random.shuffle(p); p=[base+i for i in p]
        fp(ox,oy,[(sx*2.2,(2*i-5)*pitch/2,0.9,pitch*0.55,p[2*i+(sx>0)]) for i in range(6) for sx in (-1,1)])
        for i in range(4):
            px,py=[(-3.5,-3.5),(3.5,-3.5),(-3.5,3.5),(3.5,3.5)][i]; dx,dy=((0.5,0) if i%2 else (0,0.5))
            fp(ox+px,oy+py,[(-dx,-dy,0.5,0.5,p[12+2*i]),(dx,dy,0.5,0.5,p[13+2*i])])
o.append(')'); open(out+'.kicad_pcb','w').write("\n".join(o)+"\n")
json.dump({"board":{"design_settings":{"rules":{"min_clearance":0.1,"min_track_width":0.15,"min_via_diameter":0.4,"min_through_hole_diameter":0.2,"min_via_annular_width":0.1,"min_copper_edge_clearance":0.3,"min_hole_clearance":0.2,"min_hole_to_hole":0.25}}},"net_settings":{"meta":{"version":5},"classes":[{"name":"Default","clearance":0.15,"track_width":0.2,"via_diameter":0.5,"via_drill":0.25,"priority":2147483647}]}},open(out+'.kicad_pro','w'))
