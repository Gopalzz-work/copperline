# aux.py in out dx dy : move the drill origin
import re,sys
t=open(sys.argv[1]).read()
def f(m): return '(aux_axis_origin %g %g)'%(float(m[1])+float(sys.argv[3]),float(m[2])+float(sys.argv[4]))
t,n=re.subn(r'\(aux_axis_origin ([-\d.]+) ([-\d.]+)\)',f,t);assert n==1
open(sys.argv[2],'w').write(t)
