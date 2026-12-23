"""Put one deliberate fault at a time into the router and see if a test finds it.

Use: python3 faults.py search|board BUILD [part of a name ...]
BUILD is a CMake build folder with libcopperline_core.a. "search" uses faults_search.json and the
test groups of engine/tests/test_route*.c. "board" uses faults_board.json and test_route_board.c.
A line "SURVIVES" is a fault that no test finds. The first line is a run without a fault. If it
says "found", a test already fails, and the other lines have no meaning."""
import glob
import json
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
WIP = os.path.dirname(HERE)
ROOT = os.path.dirname(os.path.dirname(WIP))
SEARCH = ['check', 'ends', 'again', 'cases', 'failed', 'narrow', 'sizes', 'random 1 100', 'speed']
kind, build, wanted = sys.argv[1], os.path.abspath(sys.argv[2]), sys.argv[3:]
folders = [ROOT + '/engine/src'] + ([WIP + '/engine/src'] if kind == 'board' else [])
include = ['-I' + folder for folder in reversed(folders)] + ['-I' + ROOT + '/engine/tests']
if kind == 'board':
    tests, runs = [WIP + '/engine/tests/test_route_board.c'], ['']
else:
    tests = glob.glob(ROOT + '/engine/tests/test_route*.c') + [ROOT + '/engine/tests/route_testing.c']
    runs = SEARCH
flags = ['-std=c11', '-O2', '-w']


def compile_one(source, target):
    return subprocess.run(['gcc'] + flags + include + ['-c', source, '-o', target],
                          capture_output=True, text=True).returncode == 0


def try_fault(work, objects, fault):
    source = next(f + '/' + fault['file'] for f in folders if os.path.exists(f + '/' + fault['file']))
    text = open(source).read()
    for old, new in fault['changes']:
        if old not in text:
            return 'OLD TEXT ' + fault['name']
        text = text.replace(old, new, 1)
    with tempfile.TemporaryDirectory(dir=work) as folder:
        changed = folder + '/' + fault['file']
        open(changed, 'w').write(text)
        if not compile_one(changed, folder + '/changed.o'):
            return 'NO BUILD ' + fault['name']
        others = [path for name, path in objects.items() if name != fault['file']]
        subprocess.run(['gcc', '-o', folder + '/test', folder + '/changed.o'] + others
                       + [build + '/libcopperline_core.a', '-lm'], check=True, capture_output=True)
        for run in runs:
            try:
                result = subprocess.run([folder + '/test'] + run.split(), capture_output=True,
                                        text=True, timeout=120)
            except subprocess.TimeoutExpired:
                return 'found    ' + fault['name'] + ': ' + run + ' has no end'
            if result.returncode != 0:
                lines = (result.stdout + result.stderr).strip().split('\n')
                return 'found    ' + fault['name'] + ': ' + run + ' ' + lines[0][-100:]
    return 'SURVIVES ' + fault['name']


with tempfile.TemporaryDirectory() as work, ThreadPoolExecutor(os.cpu_count()) as pool:
    sources = tests + glob.glob(ROOT + '/engine/src/route*.c')
    sources += glob.glob(WIP + '/engine/src/route_board*.c') if kind == 'board' else []
    objects = {os.path.basename(s): work + '/' + os.path.basename(s)[:-2] + '.o' for s in sources}
    if not all(pool.map(lambda s: compile_one(s, objects[os.path.basename(s)]), sources)):
        sys.exit('A source does not compile without a fault.')
    print('without a fault:', try_fault(work, objects, {'name': '', 'file': 'route.c', 'changes': []}))
    faults = json.load(open(HERE + '/faults_' + kind + '.json'))
    faults = [f for f in faults if not wanted or any(w in f['name'] for w in wanted)]
    for line in pool.map(lambda f: try_fault(work, objects, f), faults):
        print(line, flush=True)
