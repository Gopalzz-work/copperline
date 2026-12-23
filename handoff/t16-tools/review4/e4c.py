from lib import *
import math,time
N=int(sys.argv[1]);K=int(sys.argv[2])
def ring(n,r,w):
    h=n//2; a=[math.pi*1.5*i/(h-1) for i in range(h)]
    P=[(r*math.cos(t)-r-w/2,r*math.sin(t)) for t in a]+[((r+w)*math.cos(t)-r-w/2,(r+w)*math.sin(t)) for t in reversed(a)]
    return '(pts '+' '.join('(xy %.5f %.5f)'%q for q in P)+')'
b=rect(0,0,200,200)
for k in range(K):
    b+=f'(zone (net "A") (layer "F.Cu") (hatch edge 0.5) (connect_pads (clearance 0.2)) (min_thickness 0.25) (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5)) (polygon {ring(N,20+k,0.5).replace("(xy ","(xy ")}))\n' if 0 else ''
    b+=fp(100+0*k,100,f'(pad "1" smd custom (at {20.25+k} 0) (size 0.3 0.3) (layers "F.Cu") (net "A") (options (clearance outline) (anchor circle)) (primitives (gr_poly {ring(N,20+k,0.5)} (width 0) (fill yes))))'.replace('(xy ','(xy '))
p=write('e4c',b); print(os.path.getsize(p))
t=time.time();print(tool('job',p),time.time()-t)
t=time.time();print(tool('count',p),time.time()-t)
