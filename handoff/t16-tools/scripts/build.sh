cd /home/user/copperline
S="engine/src/dsn_job.c engine/src/dsn_write.c engine/src/ses_geom.c engine/src/ses_read.c engine/src/ses_check.c engine/src/freerouting_result.c engine/src/freerouting_run.c engine/src/text.c engine/src/platform/posix.c engine/src/platform/list_common.c engine/src/platform/interrupt.c"
F="-g -fsanitize=address,undefined -fno-sanitize-recover=undefined -std=c11 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror -Iengine/src -D_GNU_SOURCE -DCOPPERLINE_PLATFORM_LINUX=1"
clang $F engine/tests/test_ses.c $S -o /tmp/ts & clang $F engine/tests/test_freerouting.c $S -o /tmp/tf & clang $F engine/tests/test_freerouting_stub.c $S -o /tmp/stub & wait
