import sys,re
# print pads of parts or nets of a board: untrusted text, parsed with regular expressions
t=open(sys.argv[1],encoding='utf8',errors='replace').read(); want=sys.argv[2]
for fp in t.split('\n\t(footprint ')[1:]:
    r=re.search(r'"Reference" "([^"]*)"',fp); v=re.search(r'"Value" "([^"]*)"',fp)
    for p in re.split(r'\n\t\t\(pad ',fp)[1:]:
        n=re.search(r'\(net (?:\d+ )?"([^"]*)"',p); f=re.search(r'pinfunction "([^"]*)"',p); ty=re.search(r'pintype "([^"]*)"',p)
        num=re.match(r'"([^"]*)"',p)
        if n and (r.group(1)==want or n.group(1)==want): print(r.group(1),v.group(1) if v else '',num.group(1),f and f.group(1),ty and ty.group(1),n.group(1))
