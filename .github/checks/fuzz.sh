#!/usr/bin/env bash
set -euo pipefail
# No device access. Each executable reads a single test case on stdin.
mkdir -p fuzz seeds/{importer,order,spacing}
bun --no-install -e 'import {synthetic} from "./.ci-fixture/prototype/panel.mjs"; console.log(JSON.stringify(synthetic()))' > seeds/importer/input
printf '401122330' > seeds/order/input
printf '010:.##...\n' > seeds/spacing/input
export AFL_NO_UI=1 AFL_SKIP_CPUFREQ=1 AFL_USE_ASAN=1
export ASAN_OPTIONS=abort_on_error=1:detect_leaks=0:symbolize=0
# The disposable VM must report crashes directly, not through a crash collector.
sudo sysctl -w kernel.core_pattern=core
for target in importer order spacing; do
  libs=()
  if [[ $target == importer ]]; then libs=(-ljq); fi
  afl-clang-fast -std=c11 -O1 -g ".ci-fixture/prototype/$target.c" -o "$target" "${libs[@]}"
  "./$target" < "seeds/$target/input" > /dev/null
  afl-fuzz -V 30 -m none -i "seeds/$target" -o "fuzz/$target" -- "./$target" > "evidence/$target.log" 2>&1
  dir="fuzz/$target/default"
  stats="$dir/fuzzer_stats"
  cp "$stats" "evidence/$target.stats"
  failures=$(find "$dir/crashes" "$dir/hangs" -type f -print -quit)
  test -z "$failures"
  awk '$1 == "run_time" && $3 >= 30 { complete=1 }
       $1 == "execs_done" && $3 >= 100 { ran=1 }
       $1 == "saved_crashes" && $3 == "0" { safe=1 }
       $1 == "saved_hangs" && $3 == "0" { live=1 }
       END { exit !(complete && ran && safe && live) }' "$stats"
done
