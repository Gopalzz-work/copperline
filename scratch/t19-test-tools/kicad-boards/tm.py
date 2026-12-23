import shutil,os,time
from run1 import *
F='/home/user/copperline/fixtures/fab/mini'
W='tmw';shutil.rmtree(W,ignore_errors=True);shutil.copytree(F,W);os.remove(W+'/copperline-package.json')
t=open(W+'/fab-mini-F_Silkscreen.gto').read()
nm='A'*240
b=''.join('%%AM%s%05d*1,1,1,0,0*%%\n'%(nm,i) for i in range(1020))+''.join('%%ADD%d%s%05d*%%\n'%(100+i,nm,1019) for i in range(900))
t2=t.replace('M02*',b+'M02*')
j=0
open(W+'/fab-mini-F_Silkscreen.gto','w').write(t2)
j=chk(W);print('1 file',j.get('t'),fl(j),[n for n in nc(j)][:5])
u=t2.replace('Legend,Top','AssemblyDrawing,Top')
for i in range(60):open(W+'/d%02d.gbr'%i,'w').write(u)
j=chk(W);print('60 files',j.get('t'),fl(j),j.get('error'),nc(j)[:5])
