import sys,re
p=sys.argv[1];s=open(p).read()
# net of B: replace its first path by one over the ring of pad A on In1 (layer l1)
i=s.index('(net n%s'%sys.argv[2] if len(sys.argv)>2 else '(net n1')
j=s.index('(path',i); k=s.index(')',j)
o=s[j:k]
print(o,file=sys.stderr)
s=s[:k+1]+''+s[k+1:]
# origin: middle of the board (10,7): y up, 0.1um units -> 10 per um
new='(path l1 2000\n -99999 0\n 0 0)'
import os
new=open('/tmp/w5/n/newpath').read()
s=s[:j]+o+')\n)\n(wire\n'+new+s[k+1:]
open(p,'w').write(s)
