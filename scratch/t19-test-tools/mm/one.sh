# one.sh board n : the same board with a drill origin, exported in both ways, must have equal failures
S=/path/to/work; cd $S/mm
i=$2; for k in 1 2 3; do [ -f m$i.kicad_pcb ] || python3 aux.py $1 m$i.kicad_pcb $i >/dev/null 2>&1; done
[ -f m$i.kicad_pcb ] || { echo "$i $1 NO BOARD"; exit; }
L=$(python3 -I - m$i.kicad_pcb <<'Q'
import re,sys
t=open(sys.argv[1]).read(200000)
print(','.join(re.findall(r'"((?:F|B|In\d+)\.Cu)"',t.split('(setup')[0])+['F.Paste','B.Paste','F.Silkscreen','B.Silkscreen','F.Mask','B.Mask','Edge.Cuts']))
Q
)
[ -d a$i ] || LAYERS=$L bash $S/review10/exp.sh m$i.kicad_pcb a$i
[ -d d$i ] || LAYERS=$L DEXTRA="--drill-origin plot" EXTRA="--use-drill-file-origin" PEXTRA="--use-drill-file-origin" bash $S/review10/exp.sh m$i.kicad_pcb d$i
P=/home/user/copperline/profiles/fab-jlcpcb.json
for v in a d; do for w in b n; do x=; [ $w = b ] && x="--board m$i.kicad_pcb"; ${B:-$S/b/copperline} check package $v$i --profile $P $x > $v$i$w.json; done; done
python3 -I - $i $1 <<'Q'
import json,sys,collections
i=sys.argv[1]
def g(n):
    d=json.load(open(n+'.json'))
    if 'netlist_origin' not in d: return ('ERR',str(d)[:200]),None,None
    st={c['check']:(c['state'],c.get('failed')) for c in d['checks']}
    return d['failures_total'],st,collections.Counter(f['code'] for f in d['failures'])
r={v+w:g(v+i+w) for v in 'ad' for w in 'bn'}
o=[]
for w in 'bn':
    a,d=r['a'+w],r['d'+w]
    if a[1]!=d[1]: o.append((w,a[0],d[0],{k:(a[1][k],d[1][k]) for k in a[1] if a[1][k]!=d[1][k]} if a[1] and d[1] else (a,d)))
print(i,sys.argv[2].split('/')[-1],[r[k][0] for k in r],'DIFF '+str(o)[:700] if o else 'same',dict(r['ab'][2] or {}))
Q
