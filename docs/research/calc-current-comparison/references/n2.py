import re
src=open('necks.py').read(); src=src[:src.index('W=.5\nfor name')]
exec(src)
W=.5
for half,out in ((.6,.5),(1.0,1.0)):
    for h in (.00625,.003125):
        print(half,out,h,run(h,.025,.05,.25,W,half,out),flush=True)
