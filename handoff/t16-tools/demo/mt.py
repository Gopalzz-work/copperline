import pcbnew,re,ast
b=pcbnew.LoadBoard('/root/kisrc/demos/cm5_minima/CM5_MINIMA_3.kicad_pcb')
ns=b.GetDesignSettings().m_NetSettings
nc=pcbnew.NETCLASS('X'); nc.SetClearance(123457); ns.SetNetclass('X',nc)
src=open('/home/user/copperline/engine/tests/test_dsn_rules.c').read()
t=src[src.index('MATCHES[] = {'):]; t=t[:t.index('};')]
S=r'("(?:\\.|[^"\\])*"(?:\s*"(?:\\.|[^"\\])*")*)'
def u(s): return b''.join(ast.literal_eval('b'+x) for x in re.findall(r'"(?:\\.|[^"\\])*"',s)).decode()
n=0
for p,k,w in re.findall(r'\{'+S+r',\s*'+S+r',\s*(YES|NO|UNKNOWN)\}',t):
    p,k=u(p),u(k); n+=1
    ns.ClearNetclassPatternAssignments(); ns.SetNetclassPatternAssignment(p,'X'); ns.ClearCacheForNet(k)
    g=ns.GetEffectiveNetClass(k).GetClearance()==123457
    if w!='UNKNOWN' and g!=(w=='YES') or w=='UNKNOWN': print(repr(p),repr(k),w,'KiCad',g)
print(n, t.count('{"'))
