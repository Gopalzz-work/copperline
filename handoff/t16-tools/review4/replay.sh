#!/bin/sh
d=$(dirname "$2"); cp $SV.json "$d/result.json"; python3 -I /tmp/w5/n/mutses.py $SV.ses "$d/copperline.ses" $MS; exit 0
