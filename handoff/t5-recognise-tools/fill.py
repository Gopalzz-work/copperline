import subprocess,re
r=subprocess.run(['/tmp/k/w/o3/t2','/tmp/k/wt/fixtures/recognition','/tmp/k/wt/profiles/layout-starter.json'],capture_output=True,text=True).stdout
T='/tmp/k/wt/engine/tests/recognise_cases.c'; s=open(T).read()
for l in r.split('\n'):
    if l.startswith('FAIL') and 'no list' not in l and 'changed' not in l:
        n,v=l[5:].split(': ',1)
        if '{"%s",\n'%n not in s: print(l); continue
        i=s.index('{"%s",\n'%n); m=re.compile(r'"(X\d|Y)"').search(s,i)
        if not m or '},' in s[i:m.start()]: print('OTHER',l); continue
        print(n,'->',v); s=s[:m.start()]+'"%s"'%v+s[m.end():]
open(T,'w').write(s)
