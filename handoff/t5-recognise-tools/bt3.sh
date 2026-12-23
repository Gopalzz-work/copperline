# overlay of the branch and the unreviewed copy of the obligations; build and run
V=/tmp/k/w/ov3; O=/tmp/k/w/o3; mkdir -p $V/engine/src $V/engine/tests $V/profiles $O
cp /tmp/k/wt/engine/tests/*recognise* $V/engine/tests/; cp -r /tmp/k/wt/engine/src/platform $V/engine/src/
cp /tmp/k/wt/engine/src/*.[ch] $V/engine/src/
cp /tmp/k/wt/profiles/* $V/profiles/
cd $O
F="-std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wformat=2 -Wstrict-prototypes -Wvla -g ${OPT:--O1 -fsanitize=address,undefined}"
cd $V/engine; for f in src/recognise*.c src/board_index*.c src/layout_*.c src/json_*.c $(cd /tmp/k/wt/engine; ls src/sink*.c) src/text.c src/error.c tests/recognise_*.c tests/test_recognise.c; do
 [ -f $f ] && echo "gcc $F -I$V/engine/src -I/tmp/k/build/generated -c $V/engine/$f -o $O/$(basename $f .c).o"; done > $O/jobs
cd $O; xargs -P 4 -I{} sh -c '{}' < jobs || exit 1
gcc $F *.o /tmp/k/build/libcopperline_core.a -lm -o t2 && ./t2 /tmp/k/wt/fixtures/recognition /tmp/k/wt/profiles/layout-starter.json
