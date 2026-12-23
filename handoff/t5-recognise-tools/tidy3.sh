cd /tmp/k/w/ov3/engine/src
ls recognise*.c | xargs -P8 -I{} sh -c 'clang-tidy-18 --quiet --warnings-as-errors="*" {} -- -std=c11 -D_POSIX_C_SOURCE=200809L -I. -I/tmp/k/build/generated > /tmp/k/w/tidy3_{}.txt 2>/dev/null; echo "{} $(grep -c "error:" /tmp/k/w/tidy3_{}.txt)"'
