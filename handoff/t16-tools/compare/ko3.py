import random,subprocess,os,sys,collections
seed=int(sys.argv[1]);N=int(sys.argv[2]);random.seed(seed);U=random.uniform;C=random.choice;R=random.random
for k in('JAVA_TOOL_OPTIONS','_JAVA_OPTIONS','JDK_JAVA_OPTIONS'): os.environ.pop(k,None)
W='/tmp/w4/kt%d'%seed; os.makedirs(W,exist_ok=True); st=collections.Counter()
H='(kicad_pcb (version 20260206) (generator "pcbnew") (generator_version "10.0") (general (thickness 1.6)) (paper "A4") (layers (0 "F.Cu" signal) (2 "B.Cu" signal) (1 "F.Mask" user) (3 "B.Mask" user) (25 "Edge.Cuts" user))\n(gr_rect (start 0 0) (end 40 30) (stroke (width 0.1) (type solid)) (fill no) (layer "Edge.Cuts"))\n'
for it in range(N):
    b=H
    for i in range(4):
      for n in 'AB':
        x,y=U(4,36),U(4,26); t=C(['thru_hole','smd']); sh=C(['circle','rect','oval','roundrect']); sx=U(1.4,3); sy=sx if sh=='circle' else U(1.4,3)
        b+='(footprint "T:P" (layer "F.Cu") (at %.3f %.3f) (pad "1" %s %s (at 0 0) (size %.3f %.3f) %s (layers %s) %s (net "%s"))'%(x,y,t,sh,sx,sy,'(drill .8)' if t=='thru_hole' else '','"*.Cu" "*.Mask"' if t=='thru_hole' else '"F.Cu" "F.Mask"','(roundrect_rratio .25)' if sh=='roundrect' else '',n)
        for _ in range(random.randint(1,2) if n=='A' and i==0 else 0):
            r=C([.5,.8,1.3]); p=[U(-sx,sx)/2*r,U(-sy,sy)/2*r,U(-sx,sx)/2*r,U(-sy,sy)/2*r]
            b+='(fp_line (start %.3f %.3f) (end %.3f %.3f) (stroke (width %.2f) (type solid)) (layer "F.Cu"))'%(*p,C([.1,.2,.3]))
        b+=')\n'
        if R()<.5: b+='(gr_text "%s" (at %.3f %.3f %d) (layer "F.Cu") (effects (font (size %.2f 1) (thickness .15))))\n'%(C(['1','AB','TOP']),x+U(-2.5,2.5),y+U(-2.5,2.5),C([0,90,30]),U(.6,1.2))
    f=W+'/t%d'%it; open(f+'.kicad_pcb','w').write(b+')'); os.makedirs(f+'_d',exist_ok=True)
    r=subprocess.run([sys.argv[3],f+'.kicad_pcb','/none',f+'.json','0','64',f+'_d','25000'],capture_output=True,text=True)
    k=' '.join(r.stdout.split()[:5]); st[k]+=1
    if 'session' in r.stdout: print(it,r.stdout[:150],flush=True)
print(st)
