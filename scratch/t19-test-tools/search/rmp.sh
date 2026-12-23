# rmp.sh n: remove the plated drill file, with and without board, from both exports
S=/path/to/work; cd $S/mm; mkdir -p rp
for v in a d; do rm -rf "rp/$v$1"; cp -r $v$1 rp/$v$1; ls rp/$v$1/*-PTH.drl >/dev/null 2>&1 || exit; grep -q "^X" rp/$v$1/*-PTH.drl || exit; rm rp/$v$1/*-PTH.drl; bash $S/cmp.sh rp/$v$1 m$1.kicad_pcb; done
