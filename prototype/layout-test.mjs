import { strict as assert } from 'node:assert';
import { spawnSync } from 'node:child_process';

// First node is the controller. Pairs are directed sheet-to-sheet connections.
function solve(input, status = 0) {
  const result = spawnSync(process.argv[2], [], {input, encoding:'utf8', timeout:5000});
  if (result.error) throw result.error;
  assert.equal(result.status, status, input);
  return result.stdout.trim();
}
assert.equal(solve('201'), '01');
assert.equal(solve('403033232212110'), '0321');
assert.equal(solve('401122330'), '0123');
assert.equal(solve('430231201'), '0123');
assert.equal(solve('60112233445'), '012345');
// K4 cannot fit in one row with noncrossing links below it.
assert.equal(solve('4010203121323',3), '');
assert.equal(solve(`2${'01'.repeat(64)}`), '01');
for (const bad of ['', '1','701','301','202','200','20','201\n',`2${'01'.repeat(65)}`]) {
  assert.equal(solve(bad, 2), '');
}
process.stdout.write('PASS ordering, direction, ties, input bounds and disconnected graphs\n');
