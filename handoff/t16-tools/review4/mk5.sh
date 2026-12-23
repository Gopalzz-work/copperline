cd /home/user/copperline; ninja -C /tmp/asb copperline_core | grep -A8 "error:"; ninja -C /tmp/rel copperline_core | grep FAILED
clang -std=gnu11 -O2 -D_GNU_SOURCE -Iengine/src -w /tmp/w5/n/tool.c $(find /tmp/rel -name libcopperline_core.a) -lm -lpthread -ldl -o /tmp/w5/n/tool
clang -std=gnu11 -g -fsanitize=address,undefined -D_GNU_SOURCE -Iengine/src -w /tmp/w5/n/tool.c $(find /tmp/asb -name libcopperline_core.a) -lm -lpthread -ldl -o /tmp/w5/n/tools
