// Run only on our own synthetic fixture or a reviewed, local Circuit JSON file.
import { deepStrictEqual, equal, throws } from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync, writeFileSync, copyFileSync, mkdirSync } from 'node:fs';
import { join, resolve } from 'node:path';
import { synthetic } from './panel.mjs';

const [binary, folder, external] = process.argv.slice(2);
const exe = resolve(binary);
const cli = process.env.KICAD_CLI ?? 'kicad-cli';
const run = (command, args) => execFileSync(command, args, {encoding:'utf8', timeout:30000});
const bun = (script, args) => run(process.execPath, [join(import.meta.dir, script), exe, ...args]);
const sch = join(folder, 'panel.kicad_sch');
const start = performance.now();
bun('generate.mjs', external ? [folder, external] : [folder]);
const generated = performance.now();
function check(dir) {
  const design = join(dir, 'panel.kicad_sch');
  const xml = join(dir, 'nets.xml');
  const erc = join(dir, 'erc.json');
  run(cli, ['sch','export','netlist','--format','kicadxml','-o',xml,design]);
  run(cli, ['sch','erc','--format','json','--exit-code-violations','-o',erc,design]);
  const sheets = JSON.parse(readFileSync(erc, 'utf8')).sheets;
  equal(sheets.length, 1);
  deepStrictEqual(sheets[0].violations, []);
  return xml;
}
const xml = check(folder);
run(cli, ['sch','export','pdf','-o',join(folder,'panel.pdf'),sch]);
const exported = performance.now();
process.stdout.write(bun('verify.mjs',[xml]));

// Narrow edit experiment on a disposable, KiCad-resaved copy, never on the input.
const edit = join(folder, 'edit');
mkdirSync(edit);
for (const name of ['panel.kicad_pro','panel.kicad_sch','Trial.kicad_sym','sym-lib-table']) {
  copyFileSync(join(folder, name), join(edit, name));
}
const copy = join(edit, 'panel.kicad_sch');
run(cli, ['sch', 'upgrade', '--force', copy]);
const before = readFileSync(copy,'utf8');
const annotated = before.replace('Dry contacts close', 'Operator note: dry contacts close');
if (before === annotated) throw Error('Expected note not found');
function changeR2(text) {
  // Only the exact, re-saved KiCad 10 fixture is supported. Refuse other shapes.
  const pattern = /(\n\t\(symbol\s+\(lib_id "Trial:Panel_R2"\)(?:(?!\n\t\)).)*?\(property "Reference" "R2"(?:(?!\n\t\)).)*?\(property "Value" ")([^"]+)"/gs;
  const matches = Array.from(text.matchAll(pattern));
  if (matches.length !== 1 || matches[0][2] !== '10k') throw Error('R2 conflict');
  return text.replace(pattern, (_, prefix) => `${prefix}12k"`);
}
const updated = changeR2(annotated);
equal(updated.replace('"12k"','"10k"'), annotated);
throws(() => changeR2(updated), /R2 conflict/);
writeFileSync(copy,updated);
const editXml = check(edit);
process.stdout.write(bun('verify.mjs',[editXml,'12k']));
process.stdout.write('PASS ERC on both sheets, re-save, simulated note preservation, scoped R2 change and conflict refusal\n');

const input = external ? readFileSync(external) : JSON.stringify(synthetic());
const durations = [];
for (let i=0; i<105; ++i) {
  const t = performance.now();
  execFileSync(exe, [], {input, timeout:5000});
  if (i>=5) durations.push(performance.now()-t);
}
durations.sort((a,b)=>a-b);
process.stdout.write(JSON.stringify({ input:external ?? 'synthetic', generation_ms: generated-start,
  generation_and_kicad_ms:exported-start, importer_process_ms: {runs:100, p50:durations[49], p95:durations[94]} },null,2)+'\n');
