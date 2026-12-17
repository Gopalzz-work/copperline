import { strict as assert } from 'node:assert';
import { spawnSync } from 'node:child_process';

// CTest runs in the configured build directory. Only run the local spacing target.
function spacing(input,status=0) {
  const result = spawnSync(process.platform==='win32' ? './spacing.exe' : './spacing',[],{input,timeout:5000,encoding:'utf8'});
  if (result.error) throw result.error;
  assert.equal(result.status,status,input.slice(0,80));
  if (status!==0) assert.equal(result.stdout,'');
  return result.stdout.trim().split(/\r?\n/).map(line=>line.split(' ').map(Number));
}
// Two movable wire intervals around a rigid symbol. Expand the shorter gap first.
assert.deepEqual(spacing('010:.##...\n004:####\n000:\n'),[[0,4,5,6,7,8,10],[0,1,2,3,4],[0]]);
assert.deepEqual(spacing('008:.+..\n'),[[0,4,5,6,8]]);
assert.equal(spacing(`240:${'.'.repeat(240)}\n`)[0].length,241);
for (const bad of ['', '004:#', '003:####\n', '004:##\n', '006:.x.\n', '241:.\n', 'abc:..\n','000:\n'.repeat(65)]) {
  spacing(bad,2);
}
process.stdout.write('PASS elastic gaps, rigid pin spacing, boundary and refusal cases\n');
