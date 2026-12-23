from t2 import *
seed=int(sys.argv[1]);R=random.Random(seed)
kind=R.choice(['tht','smd','mix','offt','offs','offmix']);data=make(R,{'kind':kind,'samedir':R.random()<.4})
org=R.choice([(0,0),(100000000,-140000000),(101000000,-139000000),(100123000,-139456000),(102540000,-140000000)])
write('p2',data,org)
for p in data[0]:print(p.ref,p.pin,p.x,p.y,p.off,p.w,p.h,p.shape,p.drill)
for B in('b/copperline','r14old_copperline'):
    j=chk('p2',binp=S+B);print(j['failures_total'],[(x['check'],x['code'],x['object'],x.get('other'),x['x'],x['y']) for x in j['failures'] if x['check'] in('drill','connections')],nc(j)[:0],j['netlist_origin'],[x for x in nc(j) if x[0] in('drill','connections')])
