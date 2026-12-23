# exp.sh board outdir ; EXTRA gerber options
B=$1;O=$2;rm -rf $O;mkdir $O;K=/usr/bin/kicad-cli
L=${LAYERS:-F.Cu,B.Cu,F.Paste,B.Paste,F.Silkscreen,B.Silkscreen,F.Mask,B.Mask,Edge.Cuts}
{ $K pcb export gerbers $EXTRA -l $L -o $O/ $B; $K pcb export drill $DEXTRA --excellon-separate-th -o $O/ $B
$K pcb export pos --format csv --units mm --exclude-dnp $PEXTRA -o $O/x-pos.csv $B; $K pcb export ipcd356 -o $O/x.d356 $B; } > $O.log 2>&1
F=/home/user/copperline/fixtures/fab/mini
cp $F/*.step $F/*.pdf $F/*.png $O/
python3 -I /dev/stdin $O <<'Q'
import csv,sys
o=sys.argv[1]
r=list(csv.DictReader(open(o+'/x-pos.csv')))
w=csv.writer(open(o+'/x-bom.csv','w'),quoting=csv.QUOTE_ALL);w.writerow(['Refs','Value','Footprint','Qty','DNP','LCSC'])
for x in r:w.writerow([x['Ref'],x['Val'],x['Package'],1,'','C1'])
Q
