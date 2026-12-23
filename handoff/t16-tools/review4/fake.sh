#!/bin/sh
# run the real router, then change its session with $MUT (python file)
d=$(dirname "$2"); /tmp/fr-real.sh "$@"; r=$?; python3 "$MUT" "$d/copperline.ses"; cp "$d/copperline.ses" /tmp/w5/n/last.ses; exit $r
