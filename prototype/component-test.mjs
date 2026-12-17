import { strict as assert } from 'node:assert';
import { layout } from './component-layout.mjs';
import { components } from './component-model.mjs';
import { one, property } from './overview-model.mjs';

// A small original fixture with two identical connector symbols. No project data.
const library=`(lib_symbols (symbol "Trial:Jack" (symbol "Jack_1_1"
  (pin passive line (at -2.54 0 0) (number "1")))))`;
function row(n,y) {
  return `(symbol (lib_id "Trial:Jack") (at 50.8 ${y} 0) (unit 1) (uuid "jack-${n}")
    (property "Reference" "J${n}" (at 50.8 ${y} 0) (effects))
    (property "Value" "INPUT" (at 50.8 ${y} 0) (effects)))
    (wire (pts (xy 38.1 ${y}) (xy 48.26 ${y})) (stroke (width 0)) (uuid "wire-${n}"))
    (hierarchical_label "IN${n}" (shape input) (at 38.1 ${y} 180) (uuid "input-${n}"))`;
}
const input=`(kicad_sch (uuid "demo") (paper "A4") ${library} ${row(2,76.2)} ${row(1,50.8)})`;
const context={title:'Connector test',path:'TEST',nets:new Map([['J1.1','/A'],['J2.1','/B']]),errors:0};
const simulate=source=>layout(source,process.argv[2],context).result;
const output=simulate(input);
assert.equal(output,simulate(input));
assert(output.includes('"J1.1"') && output.includes('"/B"'));
// Use only electrical objects for the second pass. Decorative graphics are not inputs.
const electrical=output.slice(0,output.indexOf('\n(text '));
const {groups}=components(`${electrical})`);
assert.equal(groups.length,2);
const [upper,lower]=groups;
assert(upper.axes[1].lo<lower.axes[1].lo);
for (const group of groups) {
  const [part]=group.parts;
  assert.equal(part.points[0][0]-part.pins[0][0],2);
  assert.equal(group.ports.length,1);
  assert.equal(one(property(part.node,'Value'),'at')[3],'0');
  assert(group.axes[0].size>10);
}
assert.throws(()=>simulate(input.replace('(unit 1)','(unit 1) (locked yes)')),/Locked item/);
assert.throws(()=>simulate(input.replace('38.1','38.2')),/Off grid/);
assert.throws(()=>simulate(input.replace('(wire ','(bus ')),/Unsupported drawing item/);
assert.throws(()=>simulate(input.replace('48.26 76.2','48.26 77.47')),/orthogonal/);
process.stdout.write('PASS connector ordering, stretch, pin geometry and refusal cases\n');
