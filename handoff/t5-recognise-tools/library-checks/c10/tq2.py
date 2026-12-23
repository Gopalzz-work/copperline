import sys; src=open('c10/tqn.py').read().split('with ThreadPoolExecutor')[0]; exec(src)
for i,(w,n) in enumerate([(w,n) for w in sys.argv[1:] for n in ('VRAW','N%d')]): print(one((100+i,(w,n))))
