cd /home/user/copperline
cmake -S . -B /tmp/geb -G Ninja -DCOPPERLINE_REAL_KICAD_TESTS=OFF -DCMAKE_BUILD_TYPE=Release > /tmp/geb.cfg 2>&1 || { tail -20 /tmp/geb.cfg; exit 1; }
cmake --build /tmp/geb > /tmp/geb.log 2>&1 || { grep -E "error|warning" -A5 /tmp/geb.log | head -40; exit 1; }
ctest --test-dir /tmp/geb -L '^part-freerouting$' --no-tests=error --output-on-failure
