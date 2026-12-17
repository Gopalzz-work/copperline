import { strict as assert } from 'node:assert';
import { join, resolve } from 'node:path';
import { classify, locate, profile, requireLibraries } from './kicad.mjs';

const root = resolve('fixture with spaces');
const binary = join(root,'bin','kicad-cli');
const share = join(root,'share','kicad');
assert.deepEqual(locate({cli:binary}), {cli:binary,share});
assert.equal(locate({cli:binary,share:root}).share,root);
assert.throws(()=>locate({cli:'./from-project'}), /absolute/);
assert.throws(()=>locate({cli:binary,share:'relative'}), /absolute/);
assert.throws(()=>requireLibraries(root), /KICAD_SHARE/);
for (const version of profile.versions) {
  assert.equal(classify(version),'supported');
}
for (const version of ['10.0.9999','99.0.0','0.0.1']) {
  assert.throws(()=>classify(version),/not validated/);
  assert.equal(classify(version,true),'candidate');
}
for (const version of ['','10','10.0.8\n11.0.0','10.0.8-beta','not a version']) {
  assert.throws(()=>classify(version), /version/);
}
process.stdout.write('PASS KiCad paths, library checks and release selection\n');
