#!/bin/sh
d=$(dirname "$2"); /tmp/fr-real.sh "$@"; r=$?; cp "$d/copperline.ses" $SV.ses; cp "$d/result.json" $SV.json; exit $r
