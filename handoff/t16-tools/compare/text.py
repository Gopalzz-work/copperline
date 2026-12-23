import pcbnew, json, subprocess, os, sys, random
from shapely.geometry import Polygon
random.seed(5)
fonts=['']+sys.argv[1:]
strs=['—','——————','漢字漢字','WWWWWWWW','MMMM','@@@@','%%%%','﷽','⸻⸻','ĲĲĲ','ǆǆ','Ⅷ','😀😀','…………','~{W}W','W^{W}_{W}','A\\nB\\nC\\nD\\nE\\nF','WW\\nWWWWWWW\\nW','㎒㎒㎒','‱‱','ﬃﬃ','ÅÅ','ÅÅ\\nÅg\\nÇj','꧅','ꙮ','ᚙ᚛','𒐫','𒈙']
H='(kicad_pcb (version 20260206) (generator "pcbnew") (generator_version "10.0") (general (thickness 1.6)) (paper "A4") (layers (0 "F.Cu" signal) (2 "B.Cu" signal) (1 "F.Mask" user) (3 "B.Mask" user) (25 "Edge.Cuts" user))\n(gr_rect (start 0 0) (end 400 400) (stroke (width 0.1) (type solid)) (fill no) (layer "Edge.Cuts"))\n(footprint "T:P" (layer "F.Cu") (at 5 5) (pad "1" smd rect (at 0 0) (size 1 1) (layers "F.Cu") (net "A")))'
n=0
for fo in fonts:
  for st in strs:
    for eff in ['','bold','italic','bold italic']:
      for kn in ['',' knockout']:
        for j in ['','(justify left top)','(justify right bottom)']:
          for (sx,sy,th) in ((1,1,.15),(1,1,.3),(2,.7,.1),(.7,2,.1)):
            t='(gr_text "%s" (at 200 200 0) (layer "F.Cu"%s) (effects (font %s (size %s %s) (thickness %s) %s) %s))'%(st,kn,'(face "%s")'%fo if fo else '',sy,sx,th,eff,j)
            open('a/t.kicad_pcb','w').write(H+t+')')
            r=subprocess.run(['./dump','a/t.kicad_pcb','/none','a/t.json'],capture_output=True,text=True)
            if r.returncode: print('REF',st,r.stdout.strip()[:80]); continue
            A=[Polygon(a['p']) for a in json.load(open('a/t.json'))['areas'] if len(a['p'])==4]
            b=pcbnew.LoadBoard('a/t.kicad_pcb'); d=[x for x in b.GetDrawings() if x.GetLayer()==pcbnew.F_Cu][0]
            ps=pcbnew.SHAPE_POLY_SET(); d.TransformShapeToPolygon(ps,pcbnew.F_Cu,0,1000,pcbnew.ERROR_OUTSIDE)
            if ps.OutlineCount()==0: continue
            bb=ps.BBox(); ar=A[0].bounds if A else (0,0,0,0)
            over=max(ar[0]-bb.GetLeft(),bb.GetRight()-ar[2],ar[1]-bb.GetTop(),bb.GetBottom()-ar[3]); n+=1
            if over>0: print('OUT',fo,st,eff,kn,j,(sx,sy,th),'over mm',over/1e6)
print(n)
