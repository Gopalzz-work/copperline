import random,os,shutil,sys,json
from run1 import *
def rnd(v): return int(v/2540+(0.5 if v>=0 else -0.5))   # KiCad rounds to 0.0001 inch
class Pad: pass
def clash(d):
    it=[(p.cx,p.cy,p.w/2,p.h/2) for p in d[0]]+[(v[0],v[1],3e5,3e5) for v in d[1]]+[(p.x,p.y,4e5,4e5) for p in d[0] if False]+[(a,b,c/2,c/2) for a,b,c in d[2]]
    it.sort()
    for i,a in enumerate(it):
        for b in it[i+1:]:
            if b[0]-a[0]>5e6:break
            if abs(a[0]-b[0])<a[2]+b[2]+1e4 and abs(a[1]-b[1])<a[3]+b[3]+1e4:return True
    return False
def make(R,opt):
    while True:
        d=make1(R,opt)
        if not clash(d):return d
def make1(R,opt):
    parts=[];pads=[];vias=[];npth=[]
    n=R.choice([1,2,3,6,12,30]) if 'n' not in opt else opt['n']
    longp=R.choice(['U','R','SWITCH','CONNECTOR','RELAY_','J'])
    grid=R.random()<.5
    pitch=R.choice([2540000,5080000,1270000*3,19050000])
    kind=opt.get('kind') or R.choice(['tht','smd','mix','offt','offs','offmix'])
    cells=[(a,b) for a in range(6) for b in range(6)];R.shuffle(cells)
    if grid: pitch=R.choice([12700000,19050000,25400000])
    for i in range(n):
        ref='%s%d'%(longp,i+1)
        if grid: x,y=(i%6)*pitch*2,(i//6)*pitch*2
        else: x,y=cells[i][0]*52000000//2*1+R.randrange(0,2000)*1000,cells[i][1]*44000000//2+R.randrange(0,2000)*1000
        k={'tht':'tht','smd':'smd','offt':'offt','offs':'offs','mix':R.choice(['tht','smd']),'offmix':R.choice(['tht','smd','offt','offs'])}[kind]
        c=R.choice([2,3,4,8]); rows=R.choice([1,2]); rot=R.randrange(4)
        ox=R.choice([200000,450000,600000,900000]);rot2=R.randrange(4) if not opt.get('samedir') else 0
        for q in range(c):
            px,py=(q//rows)*2540000,(q%rows)*2540000
            p=Pad(); o=[(ox,0),(0,ox),(-ox,0),(0,-ox)][rot2] if k.startswith('off') else (0,0)
            p.off=o
            dx,dy=[(px,py),(py,-px),(-px,-py),(-py,px)][rot]
            p.x,p.y=x+dx,y+dy; p.cx,p.cy=p.x+o[0],p.y+o[1]
            p.ref=ref;p.pin=str(q+1);p.tht=k in('tht','offt');p.drill=800000 if p.tht else 0
            p.w,p.h=R.choice([(1700000,1700000),(2400000,1700000)]) if p.tht else R.choice([(1000000,1500000),(1700000,1700000)])
            p.shape=R.choice('CRO')
            if p.shape=='C':p.h=p.w
            # position must be in the copper
            p.w=max(p.w,2*abs(o[0])+300000);p.h=max(p.h,2*abs(o[1])+300000)
            if p.shape=='C': p.w=p.h=max(p.w,p.h)
            p.net='N%d'%len(pads);p.f=True
            pads.append(p)
    for i in range(R.choice([0,0,1,3,20])): vias.append((R.randrange(0,90000)*1000,R.randrange(-60000,-50000)*1000-i*0,300000,'V%d'%i))
    for i in range(R.choice([0,0,2,4])): npth.append((R.randrange(0,90000)*1000,R.randrange(-45000,-30000)*1000,R.choice([3200000,2200000])))
    return pads,vias,npth
def fz(v): return ('%.3f'%(v/1e6)).rstrip('0') if v%1000==0 and not ('%.3f'%(v/1e6)).endswith('000') else '%.1f'%(v/1e6) if v%100000==0 else '%.6f'%(v/1e6)
HEAD='%%TF.ProjectId,x,1,A*%%\n%%TF.SameCoordinates,Original*%%\n%%TF.FileFunction,Copper,L%d,%s*%%\n%%TF.FilePolarity,Positive*%%\n%%FSLAX46Y46*%%\n%%MOMM*%%\n%%LPD*%%\nG01*\n'
def write(d,data,origin,opt=()):
    """origin: the drill origin of the board in the y-up coordinates of the files; the files are absolute"""
    pads,vias,npth=data; shutil.rmtree(d,ignore_errors=True);os.makedirs(d)
    X,Y=origin
    base=(100000000,-140000000)
    for l,(nm,side) in enumerate([('F_Cu.gtl','Top'),('B_Cu.gbl','Bot')]):
        o=[HEAD%(l+1,side)];ap={}
        body=[]
        def use(fn,s):
            if (fn,s) not in ap: ap[fn,s]=10+len(ap);o.append('%%TA.AperFunction,%s*%%\n%%ADD%d%s*%%\n%%TD*%%\n'%(fn,ap[fn,s],s))
            return ap[fn,s]
        for p in pads:
            if not p.f or (l==1 and not p.tht): continue
            s='C,%.6f'%(p.w/1e6) if p.shape=='C' else '%s,%.6fX%.6f'%(p.shape,p.w/1e6,p.h/1e6)
            a=use('ComponentPad' if p.tht else 'SMDPad,CuDef',s)
            body.append('D%d*\n%%TO.P,%s,%s*%%\n%%TO.N,%s*%%\nX%dY%dD03*\n%%TD*%%\n'%(a,p.ref,p.pin,p.net,p.cx+base[0],p.cy+base[1]))
        for v in vias:
            a=use('ViaPad','C,0.600000');body.append('D%d*\n%%TO.N,%s*%%\nX%dY%dD03*\n%%TD*%%\n'%(a,v[3],v[0]+base[0],v[1]+base[1]))
        open(d+'/x-'+nm,'w').write(''.join(o+body)+'M02*\n')
    def drl(name,fn,holes):
        t=sorted({h[2:] for h in holes});o='M48\n; #@! TF.FileFunction,%s\nFMAT,2\nMETRIC\n'%fn
        for i,q in enumerate(t):
            if q[1]: o+='; #@! TA.AperFunction,Plated,PTH,ViaDrill\n'
            o+='T%dC%.3f\n'%(i+1,q[0]/1e6)
        o+='%\nG90\nG05\n'
        for i,q in enumerate(t):
            o+='T%d\n'%(i+1)
            for h in holes:
                if h[2:]==q:o+='X%.3fY%.3f\n'%((h[0]+base[0])/1e6,(h[1]+base[1])/1e6)
        open(d+'/x-'+name,'w').write(o+'M30\n')
    h=[(p.x,p.y,p.drill,0) for p in pads if p.tht]+[(v[0],v[1],v[2],1) for v in vias]
    if h or True: drl('PTH.drl','Plated,1,2,PTH',h)
    drl('NPTH.drl','NonPlated,1,2,NPTH',[(a,b,c,0) for a,b,c in npth])
    L=['P  JOB   x','P  UNITS CUST 0']
    def co(v,k): r=rnd(v);return '%s%06d'%('-' if r<0 else '+',abs(r))
    def rec(c,net,ref,pin,mid,dr,pl,acc,x,y):
        q='%-3s%-17s%-6.6s%s%-4.4s%s%s%s%sX%sY%sX0400Y0000R000 S0'%(c,net[:14],ref,'-' if pin else ' ',pin,mid,('D%04d'%rnd(dr)) if dr else '     ',(pl if dr else ' '),'A%02d'%acc,co(x+base[0]-X,0),co(y+base[1]-Y,0));L.append(q)
    for v in vias: rec('317',v[3],'VIA','','M',v[2],'P',0,v[0],v[1])
    for p in pads: rec('317' if p.tht else '327',p.net,p.ref,p.pin,' ',p.drill,'P',0 if p.tht else 1,p.x,p.y)
    for a,b,c in npth: rec('367','N/C','H1','','M',c,'U',0,a,b)
    open(d+'/x.d356','w').write('\n'.join(L)+'\n999\n')
def board(path,data,aux):
    pads,vias,npth=data; bx,by=100,140
    o='(kicad_pcb (version 20260206) (generator "pcbnew") (generator_version "10.0") (general (thickness 1.6) (legacy_teardrops no)) (paper "A4")\n(layers (0 "F.Cu" signal) (2 "B.Cu" signal) (1 "F.Mask" user) (3 "B.Mask" user) (13 "F.Paste" user) (15 "B.Paste" user) (25 "Edge.Cuts" user))\n(setup (pad_to_mask_clearance 0) (aux_axis_origin %g %g))\n'%aux
    refs={}
    for p in pads: refs.setdefault(p.ref,[]).append(p)
    for r,ps in refs.items():
        o+='(footprint "a:b" (layer "F.Cu") (at 0 0) (property "Reference" "%s" (at 0 0 0) (layer "F.Fab")) (property "Value" "v" (at 0 0 0) (layer "F.Fab"))\n'%r
        for p in ps:
            s={'C':'circle','R':'rect','O':'oval'}[p.shape]
            off=' (offset %g %g)'%(p.off[0]/1e6,-p.off[1]/1e6) if p.off!=(0,0) else ''
            dr='(drill%s%s)'%(' %g'%(p.drill/1e6) if p.tht else '',off) if p.tht or off else ''
            o+=' (pad "%s" %s %s (at %.6g %.6g) (size %.6g %.6g) %s (layers %s) (net "%s"))\n'%(p.pin,'thru_hole' if p.tht else 'smd',s,bx+p.x/1e6,by-p.y/1e6,p.w/1e6,p.h/1e6,dr,'"*.Cu" "*.Mask"' if p.tht else '"F.Cu" "F.Mask"',p.net)
        o+=')\n'
    for a,b,c in npth: o+='(footprint "a:h" (layer "F.Cu") (at %.6g %.6g) (property "Reference" "H1" (at 0 0 0) (layer "F.Fab")) (pad "" np_thru_hole circle (at 0 0) (size %g %g) (drill %g) (layers "*.Cu" "*.Mask")))\n'%(bx+a/1e6,by-b/1e6,c/1e6,c/1e6,c/1e6)
    for v in vias:o+='(via (at %.6g %.6g) (size 0.6) (drill %g) (layers "F.Cu" "B.Cu") (net "%s"))\n'%(bx+v[0]/1e6,by-v[1]/1e6,v[2]/1e6,v[3])
    open(path,'w').write(o+')\n')
