from lib import *
import math,time
def poly(n,r,off): # star-like polygon
    return '(pts '+' '.join('(xy %.4f %.4f)'%((r+off*(i%2))*math.cos(2*math.pi*i/n),(r+off*(i%2))*math.sin(2*math.pi*i/n)) for i in range(n))+')'
N=int(sys.argv[1]);K=int(sys.argv[2])
b=rect(0,0,200,200)
for k in range(K):
    b+=fp(100,100,f'(pad "1" smd custom (at 0 0) (size 0.5 0.5) (layers "F.Cu") (net "A") (options (clearance outline) (anchor circle)) (primitives (gr_poly {poly(N,20+k,0.3)} (width 0) (fill yes))))')
p=write('e4',b); print(os.path.getsize(p))
t=time.time();print(tool('job',p),time.time()-t)
t=time.time();print(tool('count',p),time.time()-t)
