import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { execFileSync } from 'node:child_process';
import { kicad, profile } from './kicad.mjs';
import { synthetic } from './panel.mjs';
import { sheet } from './sheet.mjs';

export function generate(binary, dir, file) {
  const source = file ? readFileSync(file) : JSON.stringify(synthetic());
  const graph = execFileSync(binary, [], {input: source, encoding: 'utf8', timeout: 5000});
  const {sch, lib} = sheet(graph.trim().split(/\r?\n/));
  // A new directory is mandatory. Do not replace a user-edited drawing.
  mkdirSync(dir);
  const files = {
    'panel.kicad_sch': sch,
    'Trial.kicad_sym': lib,
    'sym-lib-table': `(sym_lib_table (version ${profile.libraryTable}) (lib (name "Trial") (type "KiCad") (uri "\${KIPRJMOD}/Trial.kicad_sym") (options "") (descr "Functional trial only")))\n`,
    'panel.kicad_pro': '{}\n',
    'pins.txt': graph,
    'origin.txt': file ? `External file: ${file}\n` : 'Synthetic Circuit JSON subset. Not a tscircuit export.\n',
  };
  for (const [name, content] of Object.entries(files)) writeFileSync(`${dir}/${name}`, content, {flag: 'wx'});
}

if (import.meta.main) {
  kicad();
  generate(...process.argv.slice(2));
}
