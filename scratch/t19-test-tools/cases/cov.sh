#!/bin/bash
S=/path/to/work; cd /home/user/copperline
B=$S/cov; [ -f $B/build.ninja ] || cmake -S . -B $B -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=clang "-DCMAKE_C_FLAGS=-fprofile-instr-generate -fcoverage-mapping" "-DCMAKE_EXE_LINKER_FLAGS=-fprofile-instr-generate" -DCOPPERLINE_REAL_KICAD_TESTS=OFF > $S/cov.log
cmake --build $B 2>&1 | grep -E "error|warning|FAILED" | head
mkdir -p $S/covp; rm -f $S/covp/*.profraw; LLVM_PROFILE_FILE="$S/covp/p-%m-%p.profraw" ctest --test-dir $B -j4 -R "fab|fuzz" --no-tests=error 2>&1 | tail -12
llvm-profdata-18 merge -sparse $S/covp/*.profraw -o $S/covp/c.profdata
bins=$(find $B -maxdepth 1 -type f -executable | sed 's/^/-object /'); set -- $bins
llvm-cov-18 export -summary-only -instr-profile=$S/covp/c.profdata ${bins#-object } > $S/covp/c.json 2>/dev/null
python3 - <<P
import json
d=json.load(open("$S/covp/c.json"))
for f in d['data'][0]['files']:
    n=f['filename'].split('/copperline/')[-1]
    if n.startswith('engine/src/') and any(x in n for x in ('/fab','/gerber','/drill')):
        s=f['summary']; print(f"{n:45} {s['lines']['percent']:6.2f} {s['branches']['percent']:6.2f} {s['branches']['notcovered']}")
P
python3 - <<P
import json,math
d=json.load(open("$S/covp/c.json")); parts=open('engine/parts/fab.cmake').read(); rows=[]
for f in d['data'][0]['files']:
    n=f['filename'].split('/copperline/')[-1]
    if ' '+n+'\n' in parts and n.endswith('.c') and 'engine/src/' in n:
        l=f['summary']['lines']['percent']; b=f['summary']['branches']['percent']
        rows.append(f'    "{n}": {{"line_percent": {math.floor(l)-1:.1f}, "branch_percent": {math.floor(b)-1:.1f}, "measured_line_percent": {l:.2f}, "measured_branch_percent": {b:.2f}}}')
open('engine/coverage/fab.json','w').write('{\n  "schema": "copperline.parts-coverage.v1",\n  "measured_with": "Ubuntu clang 18.1.3 llvm-cov, synthetic fixture CTest set",\n  "measured_utc": "2026-12-23",\n  "files": {\n'+',\n'.join(rows)+'\n  }\n}\n')
P
