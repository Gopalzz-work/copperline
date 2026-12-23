# board text -> kicad_pcb, using library footprints when named LIB:FP
import sys,re,os
src,out=sys.argv[1:3]
fx=open('/tmp/k/review16/tree/fixtures/recognition/common-circuits.kicad_pcb').read()
head=fx[:fx.index('\n\t(footprint ')]
q=lambda s:s.replace('"','\\"')
parts=[]
for l in open(src):
    l=l.rstrip('\n')
    if not l: continue
    if l[0]=='.': parts[-1][1].append(l[1:].split('|'))
    else: parts.append((l.split('|'),[]))
o=[head];n=0
for i,(h,pads) in enumerate(parts):
    ref,fp,val=h[:3]; x,y=(i%5)*40+30,(i//5)*40+30
    def uid():
        global n;n+=1;return '00000000-0000-4000-8000-%012x'%n
    pr=f'\n\t\t(layer "F.Cu")\n\t\t(uuid "{uid()}")\n\t\t(at {x} {y})\n\t\t(property "Reference" "{ref}" (at 0 0 0) (layer "F.SilkS") (uuid "{uid()}"))\n\t\t(property "Value" "{q(val)}" (at 0 0 0) (layer "F.Fab") (uuid "{uid()}"))\n'
    p=None
    if ':' in fp:
        lib,f=fp.split(':'); p=f'/usr/share/kicad/footprints/{lib}.pretty/{f}.kicad_mod'
    if p and os.path.exists(p):
        t=open(p).read(); body=[]
        by={a[0]:a for a in pads}
        for m in re.finditer(r'\n\t\(pad "([^"]*)".*?\n\t\)',t,re.S):
            s=m.group(0); a=by.get(m.group(1))
            s=re.sub(r'\n\t\t\((uuid|tstamp) [^\n]*','',s)
            add=f'\n\t\t(uuid "{uid()}")'
            if a: add+=f'\n\t\t(net "{a[3]}")\n\t\t(pinfunction "{a[1]}")\n\t\t(pintype "{a[2]}")'
            body.append(s[:-3]+add+'\n\t)')
        b=''.join(body)
    else:
        b='';k=len(pads)
        for j,a in enumerate(pads):
            px,py=(-2 if j<(k+1)//2 else 2),(j%((k+1)//2))*1.27
            b+=f'\n\t\t(pad "{a[0]}" smd rect (at {px} {py}) (size 1 0.6) (layers "F.Cu" "F.Mask" "F.Paste") (net "{a[3]}") (pinfunction "{a[1]}") (pintype "{a[2] or "passive"}") (uuid "{uid()}"))'
    o.append(f'\n\t(footprint "{fp}"{pr}{b}\n\t)')
open(out,'w').write(''.join(o)+'\n)\n')
