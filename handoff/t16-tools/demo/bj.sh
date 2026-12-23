cd /home/user/copperline; X="${1:-job}"
ninja -C /tmp/asb copperline_core | grep -A8 "error:\|warning:"; ninja -C /tmp/rel copperline_core | grep "FAILED"
clang -std=c11 -w -g -fsanitize=address,undefined -D_GNU_SOURCE -Iengine/src /tmp/w2/$X.c $(find /tmp/asb -name "libcopperline_core.a") -lm -lpthread -o /tmp/w2/$X-a 2>&1 | tail -5
clang -std=c11 -w -O2 -D_GNU_SOURCE -Iengine/src /tmp/w2/$X.c $(find /tmp/rel -name "libcopperline_core.a") -lm -lpthread -o /tmp/w2/$X 2>&1 | tail -5
