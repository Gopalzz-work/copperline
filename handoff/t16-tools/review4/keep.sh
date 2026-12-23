#!/bin/sh
d=$(dirname "$2"); /tmp/fr-real.sh "$@"; r=$?; cp "$d/copperline.ses" "$d/copperline.dsn" "$KD/" 2>/dev/null; exit $r
