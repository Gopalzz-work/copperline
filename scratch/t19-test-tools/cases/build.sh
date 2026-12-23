#!/bin/bash
S=/path/to/work; O=$S/mix-${OUT-fab}; mkdir -p $O; cp -ru /home/user/copperline/engine/src/. $O/; cp $S/t/m.c $O/zz_m.c; rm -f $O/zz_stubs.c; [ -f $S/t/stubs.c ] && cp $S/t/stubs.c $O/zz_stubs.c
cd $O; cat > Makefile <<'M'
SRC=$(wildcard fab*.c gerber_*.c zz_*.c board*.c) drill_read.c text.c sha256.c sink.c json_tree.c json_scan.c json_write.c json_parse.c platform/posix.c platform/list_common.c
OBJ=$(SRC:.c=.o)
x: $(OBJ)
	gcc $(SAN) -o $@ $^ -lm
%.o: %.c $(wildcard *.h)
	gcc -std=c11 -D_GNU_SOURCE -D_XOPEN_SOURCE=700 -DCOPPERLINE_PLATFORM_LINUX=1 -g $(SAN) -I. -I$(GEN) -c -o $@ $<
M
make -s -j4 SAN="${SAN--O1 -fsanitize=address,undefined}" GEN=$S/cm/generated x 2>&1 | grep -E "error|undefined|warning" | sort -u | head -20; cp x $S/t/${OUT-fab}
