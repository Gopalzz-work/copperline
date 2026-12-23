from lib import *
import time
def go(nm,pats,N,nl=4):
    b=rect(0,0,200,200)+''.join(f'(segment (start 1 1) (end 2 2) (width 0.2) (layer "F.Cu") (net "{("%%0%dd"%nl)%i}"))\n' for i in range(N))
    p=write('e10',b,pro(cls=[dict(name='X',clearance=.2)],pats=[dict(netclass='X',pattern=x) for x in pats]))
    t=time.time(); r=tool('job',p); print(nm,round(time.time()-t,1),r.replace('\n',' ')[:160])
go('dots',['(a|b)+'*83+'%d'%(100+i) for i in range(1000)],1500)
go('plain.',['.'+'a'*495+'%d'%(100+i) for i in range(1000)],1500)
go('starplus',['a?'*248+'%d'%(100+i) for i in range(1000)],1500)
go('groups',['('*30+'x'+')'*30+'(a|b|c)'*60+'%d'%(100+i) for i in range(1000)],1500)
go('class',['[a-zA-Z0-9]*'*40+'%d'%(100+i) for i in range(1000)],1500)
go('longname',['.*'*240+'%d'%(100+i) for i in range(20)],20000,40)
