// The original panel had two dangling wires and no declared external power source.
import { deepStrictEqual, equal } from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';
import { generate } from '../../.ci-fixture/prototype/generate.mjs';
import { kicad } from '../../.ci-fixture/prototype/kicad.mjs';
import { synthetic } from '../../.ci-fixture/prototype/panel.mjs';

const build = resolve(process.argv[2]);
const importer = join(build, 'importer.exe');
const tools = kicad();
const rows = synthetic();
const variants = { original: rows, reversed: rows.toReversed(), rotated: [...rows.slice(7), ...rows.slice(0, 7)] };
for (const [name, records] of Object.entries(variants)) {
  const dir = join(build, `panel-${name}`);
  const input = `${dir}.json`;
  writeFileSync(input, JSON.stringify(records), { flag: 'wx' });
  generate(importer, dir, input);
  const schematic = join(dir, 'panel.kicad_sch');
  for (const stage of ['initial', 'resaved']) {
    if (stage === 'resaved') tools.resaveCopy(schematic);
    const erc = join(dir, `erc-${stage}.json`);
    const xml = join(dir, `nets-${stage}.xml`);
    tools.erc(schematic, erc, true);
    const { sheets } = JSON.parse(readFileSync(erc, 'utf8'));
    equal(sheets.length, 1);
    deepStrictEqual(sheets[0].violations, [], `${name} / ${stage}`);
    tools.netlist(schematic, xml);
    // The pinned verifier has an independent oracle for all 34 pins and 11 nets.
    execFileSync(process.execPath, ['--no-install', '.ci-fixture/prototype/verify.mjs', importer, xml],
      { timeout: 30000, stdio: 'inherit' });
  }
  process.stdout.write(`PASS panel ${name}: clean ERC and matching connectivity before and after re-save\n`);
}
