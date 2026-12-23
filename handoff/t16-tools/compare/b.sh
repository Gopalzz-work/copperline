cd /home/user/copperline
ninja -C /tmp/asb copperline_core | grep -A8 "error:\|warning:"; ninja -C /tmp/rel copperline_core | grep "FAILED"
for X in dump route; do
clang -std=gnu11 -w -g -fsanitize=address,undefined -D_GNU_SOURCE -Iengine/src /tmp/w4/$X.c $(find /tmp/asb -name "libcopperline_core.a") -lm -lpthread -o /tmp/w4/${X}_san 2>&1 | tail -5
clang -std=gnu11 -w -O2 -D_GNU_SOURCE -Iengine/src /tmp/w4/$X.c $(find /tmp/rel -name "libcopperline_core.a") -lm -lpthread -o /tmp/w4/$X 2>&1 | tail -5
done
