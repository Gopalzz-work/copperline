# cmp.sh dir board : short results without / with board
S=/path/to/work; P=/home/user/copperline/profiles/fab-jlcpcb.json
f(){ $B check package "$@" --profile $P | python3 -I -c "
import json,sys,collections
d=json.load(sys.stdin)
st={c['check']:c for c in d['checks']}
print(d['failures_total'],dict(collections.Counter(f['code'] for f in d['failures'])),*[k[:4]+':'+st[k]['state'][:5]+':'+'' for k in ('drill','connections')],end=' ')"; }
for B in ${BINS:-$S/b/copperline}; do echo "$(basename $1) $(f $1) || $( [ -n "$2" ] && f $1 --board $2)"; done
