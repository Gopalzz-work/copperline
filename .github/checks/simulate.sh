#!/usr/bin/env bash
set -euo pipefail
# Check two synthetic 10 V dividers. Only the equal pair should meet the 5 V limit.
ngspice --version
omc --version
for bottom in 1000 3000; do
  mkdir "evidence/$bottom"
  (
    cd "evidence/$bottom"
    printf '%s\n' 'Divider' 'V1 vin 0 10' 'R1 vin vout 1000' "R2 vout 0 $bottom" \
      '.control' 'op' 'print v(vout)' 'quit' '.endc' '.end' > divider.cir
    ngspice -b divider.cir > spice.log
    printf '%s\n' 'model Divider' '  Real vout;' 'equation' \
      "  (10 - vout) / 1000 = vout / $bottom;" 'end Divider;' > Divider.mo
    printf '%s\n' 'loadFile("Divider.mo");' \
      'simulate(Divider, outputFormat="csv", stopTime=1, numberOfIntervals=2);' 'getErrorString();' > run.mos
    omc run.mos > modelica.log 2>&1
    grep -Fq 'The simulation finished successfully.' modelica.log
    grep -Eq 'resultFile = "[^"]*Divider_res.csv"' modelica.log
    if grep -Ei 'error:|LOG_(ASSERT|ERROR)|simulation failed' modelica.log; then
      exit 1
    fi
    awk -F'[, ]+' -v ohms="$bottom" '
      function check(v) {
        if (v !~ /^[0-9]+([.][0-9]+)?([eE][-+]?[0-9]+)?$/) exit 1
        expected = ohms == 1000 ? 5 : 7.5
        if (v < expected - 0.001 || v > expected + 0.001) exit 1
        if ((v > 4.9 && v < 5.1) != (ohms == 1000)) exit 1
      }
      NR == FNR && $1 == "v(vout)" && $2 == "=" { check($3); spice++ }
      NR != FNR && FNR == 1 && $2 == "\"vout\"" { header=1 }
      NR != FNR && FNR > 1 && $1 == 1 { check($2); model++ }
      END { if (spice != 1 || !header || !model) exit 1 }
    ' spice.log Divider_res.csv
  )
done
