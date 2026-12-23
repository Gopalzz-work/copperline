#!/bin/bash
S=/path/to/work; cd /home/user/copperline/engine/src
:
[ -x $S/t/fab ] || exit 1
for n in StickHub interf_u pic_programmer video; do (  $S/b/copperline check package $S/exp10/$n --profile ../../profiles/fab-jlcpcb.json --board $S/demos10/$n.kicad_pcb > $S/t/$n.json 2>$S/t/$n.err ) & done; wait
for n in StickHub interf_u pic_programmer video; do echo "=== $n"; cat $S/t/$n.err | head -20; python3 $S/t/show.py $S/t/$n.json 2>&1| cut -c1-2500 | grep -v "missing_file"; done
