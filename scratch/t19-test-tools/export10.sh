#!/bin/bash
# board outdir [extra gerber args]
b=$1; o=$2; shift 2; mkdir -p "$o" "$o.tmp"; export TMPDIR="$o.tmp"; n=$(basename "$b" .kicad_pcb)
{ kicad-cli pcb export gerbers "$@" -o "$o/" "$b"; kicad-cli pcb export drill --excellon-separate-th -o "$o/" "$b"
kicad-cli pcb export pos --format csv --units mm -o "$o/$n-pos.csv" "$b"; kicad-cli pcb export ipcd356 -o "$o/$n.d356" "$b"; } >"$o.log" 2>&1; tail -1 "$o.log"
