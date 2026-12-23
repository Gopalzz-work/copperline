#!/bin/bash
# run the fab cases at the same time; $1 = cli
S=/path/to/work; R=/path/to/work/next
for c in ${C-package profile rotation usage round documents}; do ( mkdir -p $S/wn/$c; s=$(date +%s%N); cmake -DCLI=$1 -DFIXTURES=$R/fixtures -DSOURCE_DIR=$R -DSCRIPTS=$R/engine/tests -DWORK=$S/wn/$c -P $R/engine/tests/case_fab_$c.cmake > $S/wn/$c.log 2>&1; echo "$c rc=$? $(( ($(date +%s%N)-s)/1000000 )) ms"; tail -c 900 $S/wn/$c.log ) & done; wait
