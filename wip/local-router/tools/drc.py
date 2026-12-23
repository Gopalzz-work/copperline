"""Route a real board with rb and show the violations that KiCad finds only after the routing.

Use: python3 drc.py RB BOARD.kicad_pcb OUT mode [args of rb]
RB is the program from rb.c. OUT is an empty folder. The project files beside the board are used."""
import collections
import json
import os
import shutil
import subprocess
import sys

program, source, out, options = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4:]
os.makedirs(out, exist_ok=True)
run = subprocess.run([program, source, out + '/after.kicad_pcb'] + options, capture_output=True,
                     text=True, timeout=600)
print('\n'.join(run.stdout.strip().split('\n')[-14:]))
if run.returncode:
    sys.exit(run.stderr[-500:])
os.rename(out + '/after.kicad_pcb.before.kicad_pcb', out + '/before.kicad_pcb')


def check(name):
    for end in ('.kicad_pro', '.kicad_dru'):
        if os.path.exists(os.path.splitext(source)[0] + end):
            shutil.copy(os.path.splitext(source)[0] + end, out + '/' + name + end)
    subprocess.run(['kicad-cli', 'pcb', 'drc', '--refill-zones', '--all-track-errors',
                    '--severity-error', '--severity-warning', '--format', 'json', '-o',
                    f'{out}/{name}.json', f'{out}/{name}.kicad_pcb'], check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    report = json.load(open(f'{out}/{name}.json'))
    found = collections.Counter((v['type'], tuple(sorted(i['uuid'] for i in v['items'])))
                                for v in report['violations'])
    return found, len(report['unconnected_items'])


before, open_before = check('before')
after, open_after = check('after')
print('unconnected', open_before, 'then', open_after)
print('new:', dict(collections.Counter(kind for kind, _ in (after - before).elements())))
