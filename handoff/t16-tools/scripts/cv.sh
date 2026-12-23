cd /home/user/copperline; O=/tmp/cov; rm -f $O/*
F="-std=c11 -w -g -O0 -fprofile-instr-generate -fcoverage-mapping -Iengine/src -D_GNU_SOURCE"
L=$(find /tmp/asb /tmp/rel -name libcopperline_core.a | grep rel)
for f in dsn_pad dsn_edge dsn_area dsn_board dsn_keep dsn_build dsn_text dsn_shape dsn_match dsn_rules dsn_job dsn_write ses_check ses_read ses_geom; do clang $F -c engine/src/$f.c -o $O/$f.o; done
for t in test_dsn_board test_dsn_rules test_ses; do clang $F engine/tests/$t.c $O/*.o $L -lm -lpthread -o $O/$t.x; LLVM_PROFILE_FILE=$O/$t.profraw $O/$t.x fixtures/router; done
clang $F engine/tests/test_ses_changes.c engine/tests/fuzz_ses.c engine/tests/fuzz_freerouting.c engine/tests/fuzz_dsn.c $O/*.o $L -lm -lpthread -o $O/c.x; LLVM_PROFILE_FILE=$O/c.profraw $O/c.x engine/fuzz/corpus 20000 | tail -1
llvm-profdata-18 merge $O/*.profraw -o $O/p 2>/dev/null || llvm-profdata merge $O/*.profraw -o $O/p
LC=$(command -v llvm-cov-18 || command -v llvm-cov); $LC report $O/c.x -object $O/test_dsn_board.x -object $O/test_dsn_rules.x -object $O/test_ses.x -instr-profile=$O/p engine/src/dsn_*.c engine/src/ses_*.c | awk '{print $1,$10,$13}'
