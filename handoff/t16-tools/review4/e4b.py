from lib import *
import time
N=int(sys.argv[1])
b=rect(0,0,200,200)+fp(5,5,'(pad "1" smd rect (at 0 0) (size 0.6 0.6) (layers "F.Cu") (net "A"))')+fp(5,8,'(pad "1" smd rect (at 0 0) (size 0.6 0.6) (layers "F.Cu") (net "A"))')
b+=''.join(f'(segment (start 10 {10+i%1000*0.01:.2f}) (end 100 {20+i//1000*.01:.2f}) (width 0.2) (layer "F.Cu") (net "N{i%2}") (locked yes))\n' for i in range(N))
p=write('e4b',b); print(os.path.getsize(p))
t=time.time();print(tool('job',p),time.time()-t)
t=time.time();print(tool('count',p),time.time()-t)
