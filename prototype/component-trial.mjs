// Run only on trusted single-level projects. Never save back into the source.
import { strict as assert } from 'node:assert';
import { execFileSync } from 'node:child_process';
import { copyFileSync, mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';
import { all, one, parse, property, uuid, encode } from './overview-model.mjs';
import { copyLibraries, inspect } from './project-checks.mjs';
import { layout } from './component-layout.mjs';

const [binary,input,output,...selection]=process.argv.slice(2);
assert(binary && input && output && selection.length,'component-trial.mjs spacing.exe SOURCE NEW_DIRECTORY SHEET...');
const source=resolve(input);
const dir=resolve(output);
const cli=process.env.KICAD_CLI ?? 'kicad-cli';
const read=p=>readFileSync(p,'utf8');
const save=(name,obj)=>writeFileSync(join(dir,name),JSON.stringify(obj,null,2),{flag:'wx'});
const files=readdirSync(source,{withFileTypes:true}).filter(e=>e.isFile()).map(e=>e.name);
const projects=files.filter(f=>f.endsWith('.kicad_pro'));
assert.equal(projects.length,1);
const name=projects[0].slice(0,-10);
const root=`${name}.kicad_sch`;
assert(files.includes(root),'Missing root');
const labels=process.env.COPPERLINE_CAPTIONS ? JSON.parse(read(process.env.COPPERLINE_CAPTIONS))[name] : {};
const sheets=all(parse(read(join(source,root))),'sheet');
const pathByFile=new Map();
for (const sheet of sheets) {
  const file=JSON.parse(property(sheet,'Sheetfile')[2]);
  assert(files.includes(file) && !pathByFile.has(file),'Expected unique, local child files');
  pathByFile.set(file,JSON.parse(property(sheet,'Sheetname')[2]));
}
const chosen=selection.map(stem=>`${stem}.kicad_sch`);
assert(chosen.every(f=>pathByFile.has(f)) && new Set(chosen).size===chosen.length,'Unknown or duplicate sheet');
mkdirSync(dir);
function clone(stage) {
  const target=join(dir,stage);
  mkdirSync(target);
  for (const file of files) {
    if (/\.kicad_(sch|pro|wks)$/.test(file) || ['fp-lib-table','sym-lib-table'].includes(file)) {
      copyFileSync(join(source,file),join(target,file));
    }
  }
  copyLibraries(source,target,name);
  return target;
}
const before=clone('before');
const after=clone('candidate');
const resaved=clone('resaved');
const baseline=inspect(before,root,'baseline');
const {sheets:reports}=JSON.parse(read(join(before,'baseline.erc.json')));
const nets=new Map();
for (const [,net,body] of read(join(before,'baseline.xml')).matchAll(/<net\s+[^>]*?\bname="([^"]+)"[^>]*>([\s\S]*?)<\/net>/g)) {
  for (const [,ref,pin] of body.matchAll(/<node ref="([^"]+)" pin="([^"]+)"/g)) {
    nets.set(`${ref}.${pin}`,net);
  }
}
// Check identity and manufacturing data independently of the drawing algorithm.
function manifest(sheet) {
  return all(parse(sheet),'symbol').map(node=>JSON.stringify([
    uuid(node),one(node,'lib_id')[1],one(node,'unit')[1],
    ...['dnp','in_bom','on_board'].map(key=>one(node,key)[1]),
    all(node,'property').filter(p=>p[2]!== '""').map(p=>[p[1],p[2]]).sort(),
    all(node,'pin').map(p=>[p[1],uuid(p)]).sort(),encode(one(node,'instances')),
  ])).sort();
}
const details=[];
for (const file of chosen) {
  const original=read(join(before,file));
  const path=pathByFile.get(file);
  const sheet=reports.find(report=>report.path===`/${path}/`);
  assert(sheet,`Missing ERC record for ${path}`);
  const errors=sheet.violations.filter(v=>v.severity==='error').length;
  const context={path,title:labels?.[path]??path,nets,errors};
  const start=performance.now();
  const {result,ids,...stats}=layout(original,resolve(binary),context);
  const ms=performance.now()-start;
  assert.equal(layout(original,resolve(binary),context).result,result,'Non-deterministic output');
  assert.equal(new Set(ids).size,ids.length,'Duplicate symbol UUID');
  assert.deepEqual(manifest(result),manifest(original),`Changed symbol data: ${file}`);
  for (const folder of [after,resaved]) writeFileSync(join(folder,file),result);
  details.push({file,...stats,errors,ms});
}

function verify(folder,stage) {
  const now=inspect(folder,root,stage);
  assert.deepEqual(now.graph.refs,baseline.graph.refs,'Parts changed');
  assert.deepEqual(now.graph.nets,baseline.graph.nets,'Connectivity changed');
  assert.deepEqual(now.issues,baseline.issues,'ERC changed');
  assert.equal(now.pages,baseline.pages);
}
const run=(...args)=>execFileSync(cli,['sch',...args],{timeout:60000,encoding:'utf8'});
for (const folder of [before,after]) {
  run('export','pdf','--draw-hop-over','--exclude-pdf-property-popups','--exclude-pdf-hierarchical-links','-o',join(folder,'review.pdf'),join(folder,root));
}
verify(after,'candidate');
run('upgrade','--force',join(resaved,root));
verify(resaved,'reopened');
for (const file of chosen) {
  assert.deepEqual(manifest(read(join(resaved,file))),manifest(read(join(before,file))),`Changed after re-save: ${file}`);
}
for (const file of [root,...pathByFile.keys()]) {
  if (!chosen.includes(file)) assert.equal(read(join(after,file)),read(join(before,file)));
}
save('comparison.json',{name,details,nets:baseline.graph.nets.length,issues:baseline.issues.length});
process.stdout.write(`PASS ${name}: ${details.length} changed sheets, ${baseline.graph.nets.length} identical nets, ${baseline.issues.length} unchanged ERC findings before and after re-save\n`);
