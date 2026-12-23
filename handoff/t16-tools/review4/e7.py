from lib import *
smd=lambda n,num,l:f'(pad "{num}" smd rect (at 0 0) (size 1 1) (layers "{l}") (net "{n}"))'
A='(pad "1" thru_hole circle (at 0 0) (size 2 2) (drill 0.6) (layers "*.Cu" "*.Mask") (remove_unused_layers yes) (keep_end_layers yes) (net "A"))'
b=rect(0,0,20,14)+fp(10,7,A)+fp(4,7,smd('A',1,'F.Cu'))+fp(4,2,smd('B',1,'F.Cu'))+fp(16,2,smd('B',1,'F.Cu'))
b+='(segment (start 10 7) (end 10 11) (width 0.2) (layer "In1.Cu") (net "A") (locked yes))'
p=write('e7',b,None,L4)
# track of B on In1 from (6,6.2) to (14,6.2): 0.8 mm from the centre: in the ring (radius 1), not in the hole
open('newpath','w').write('(path l1 2000\n -40000 8000\n 40000 8000)')
import subprocess
o,r=route('short',p,{'ROUTER':'/tmp/w5/n/fake.sh','MUT':'/tmp/w5/n/m7.py'})
if o: show(drc(o))
b2=b.replace('(remove_unused_layers yes) (keep_end_layers yes)','')
p=write('e7',b2,None,L4); o,r=route('control',p,{'ROUTER':'/tmp/w5/n/fake.sh','MUT':'/tmp/w5/n/m7.py'})
