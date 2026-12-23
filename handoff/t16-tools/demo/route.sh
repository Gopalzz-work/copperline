#!/bin/bash
unset JAVA_TOOL_OPTIONS _JAVA_OPTIONS JDK_JAVA_OPTIONS
# route.sh name timeout [k]
export BAD=/tmp/w2/run/$1.ses; cd /tmp/w2; mkdir -p run/$1.d; f=${D:-d}/$1.kicad_pcb
{ echo "== $1 $3"; ./rt $f ${f%pcb}pro /tmp/w2/run/$1.d run/$1$3.txt $2 $3 && python3 apply.py $f run/$1$3.txt run/$1$3 2>/dev/null; } > run/$1$3.log 2>&1; cat run/$1$3.log
