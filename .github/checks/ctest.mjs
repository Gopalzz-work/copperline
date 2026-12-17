// CTest can exit successfully with missing or disabled tests. Require each contract.
import { readFileSync } from 'node:fs';
import { equal } from 'node:assert/strict';

const xml = readFileSync(process.argv[2], 'utf8');
const cases = [...xml.matchAll(/<testcase\b[^>]*>/g)].map(m => m[0]);
for (const name of ['kicad_selection', 'component_contract', 'spacing_contract', 'order_contract', 'import_contract']) {
  const matches = cases.filter(tag => tag.includes(` name="${name}"`));
  equal(matches.length, 1, `Expected one ${name} test`);
  equal(matches[0].includes(' status="run"'), true, `${name} did not run`);
}
