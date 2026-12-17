// Run with a new output directory. Nothing is written into an existing design.
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { kicad } from './kicad.mjs';
import { deepStrictEqual, equal, throws } from 'node:assert/strict';
import { join, resolve } from 'node:path';
import { adapt, importGraph } from './dual-import.mjs';
import { draw } from './dual-sheets.mjs';
import { checkPitch, expected, groups, verifyXml } from './dual-check.mjs';

const [binary, output, share, cli] = process.argv.slice(2);
const probe = binary === '--probe';
if (probe && process.argv.length !== 3) {
  throw new Error('--probe accepts no project or output arguments');
}
const tools = kicad({cli,share,probe});
const base = tools.info.share;
const build = join(import.meta.dir,'build');
const dir = probe ? join(build,`kicad-check-${Date.now()}`) : resolve(output);
const importer = process.platform==='win32' ? 'importer.exe' : 'importer';
const exe = probe ? join(build,importer) : resolve(binary);
const { records } = await import('./dual.tsx');
const file = name => join(dir, name);
const write = (name, value) => writeFileSync(file(name), value, {flag:'wx'});
mkdirSync(dir);
write('toolchain.json',JSON.stringify(tools.info,null,2));
process.stdout.write(`KiCad ${tools.info.version} (${tools.info.status}): ${tools.info.cli}\n`);
write('source.json',JSON.stringify(records,null,2));
const warnings = records.filter(row=>row.type.endsWith('_warning'));
write('warnings.json',JSON.stringify(warnings,null,2));
const data = importGraph(exe,records);
deepStrictEqual(groups(data.graph),expected);
deepStrictEqual(importGraph(exe,records.toReversed()),data);
for (const part of Object.values(data.parts)) {
  const [lib,pattern] = part.footprint.split(':');
  const mod = readFileSync(join(base,'footprints',`${lib}.pretty`,`${pattern}.kicad_mod`),'utf8');
  const pads = [...mod.matchAll(/\(pad "(\d+)" (smd|thru_hole) /g)];
  deepStrictEqual(pads.map(m=>Number(m[1])).sort(),part.pins);
  for (const pad of pads) {
    equal(pad[2],part.path==='U1'?'thru_hole':'smd');
  }
  checkPitch(part,mod);
  const wrong = structuredClone(part);
  wrong.pads[1].x += 1;
  throws(()=>checkPitch(wrong,mod),/pitch mismatch/);
}
write('mapping.json',JSON.stringify(data.parts,null,2));
write('pins.txt', `${groups(data.graph).join('\n')}\n`);

// Keep the right-hand pin distinct even when the local reference is identical.
const right = records.find(row=>row.type==='source_group' && row.name==='RIGHT');
const r2 = records.find(row=>row.type==='source_component' && row.source_group_id===right.source_group_id && row.name==='R2');
const terminal = records.find(row=>row.type==='source_port' && row.source_component_id===r2.source_component_id && row.pin_number===1);
const biasA = records.find(row=>row.type==='source_net' && row.name==='BIAS_A');
const changed = records.map(row=>row.type==='source_trace' && row.connected_source_port_ids.includes(terminal.source_port_id)
  ? {...row,connected_source_net_ids:[biasA.source_net_id]} : row);
const after = importGraph(exe,changed);
deepStrictEqual([...after.graph].filter(([key,value])=>value!==data.graph.get(key)),[['R4.1','BIAS_A']]);
throws(()=>draw(base,after),/Fixed wire would short R4.1/);
throws(()=>adapt(records.map(row=>row===right?{...row,name:'LEFT'}:row)),/LEFT/);
throws(()=>adapt(records.map(row=>row===r2?{...row,resistance:4700}:row)),/4700/);
throws(()=>adapt(records.filter(row=>row.type!=='pcb_plated_hole')),/pad/);
throws(()=>adapt([...records,{type:'source_trace_not_connected_error'}]),/builder error/);

const pages = draw(base,data);
for (const [name,body] of Object.entries(pages)) {
  write(name,body);
}
const sch = file('dual.kicad_sch');
function verify(stage) {
  const netlist = file(`${stage}.xml`);
  const report = file(`${stage}.erc.json`);
  tools.netlist(sch,netlist);
  tools.erc(sch,report);
  verifyXml(readFileSync(netlist,'utf8'));
  const sheets = JSON.parse(readFileSync(report,'utf8')).sheets;
  equal(sheets.length,3);
  deepStrictEqual(sheets.flatMap(s=>s.violations),[]);
}
verify('before');
tools.resaveCopy(sch);
verify('after');
tools.pdf(sch,file('dual.pdf'));
equal(readFileSync(file('dual.pdf')).subarray(0,5).toString(), '%PDF-');
process.stdout.write(`PASS: 5 parts, 16 pins, 6 nets, 3 sheets, 1 multi-unit IC. ${warnings.length} builder warnings. See ${dir}\n`);
