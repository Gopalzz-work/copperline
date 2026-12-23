S=/path/to/work; cd $S/mm; mkdir -p fg
i=$1; j=$2; rm -rf "fg/f$i"; cp -r a$i fg/f$i; n=$(ls fg/f$i | grep d356$); s=$(ls a$j | grep d356$); cp "a$j/$s" "fg/f$i/$n"; bash $S/cmp.sh fg/f$i | sed "s/^f$i/f$i $j/"
