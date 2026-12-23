src=open('necks.py').read(); src=src[:src.index('W=.5\nfor name')]
src=src.replace("    for u in range(0,q,st):\n        for w in range(0,q,st):","    cxx=(sum(map(n,xs)))//2; combos=[(u,w) for u in range(0,q,st) for w in range(0,q,st)]+[(cxx%q,n(half)%q)]\n    if 1:\n        for u,w in combos:").replace("return min(res),max(res),k","return round(min(res),4),round(max(res),4),'aligned %.4f'%res[-1],k")
exec(src)
W=.5
for name,(wd,ln,gp) in {"two .025x.05 gap .25":(.025,.05,.25),"one .1x.25":(.1,.25,0)}.items():
    for h in (.0125,.00625,.003125):
        if wd/h<2: continue
        print(name,h,run(h,wd,ln,gp,W,1.0,1.0),flush=True)
