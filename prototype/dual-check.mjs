// Independent oracle for the dual buffer experiment, not a general netlist parser.
import { deepStrictEqual, equal, match, ok } from 'node:assert/strict';

export const expected = [
  'GND R2.2 R4.2 U1.4', 'V5 R1.1 R3.1 U1.8',
  'BIAS_A R1.2 R2.1 U1.3', 'BIAS_B R3.2 R4.1 U1.5',
  'OUT_A U1.1 U1.2', 'OUT_B U1.6 U1.7',
].sort();

export function groups(entries) {
  const nets = new Map();
  for (const [pin, net] of entries) {
    if (!nets.has(net)) nets.set(net, []);
    nets.get(net).push(pin);
  }
  return Array.from(nets, ([net,pins]) => `${net} ${pins.sort().join(' ')}`).sort();
}

// Compare pin-indexed distances, independent of offset and rotation.
// This checks pitch, not pad outline, orientation or manufacturing tolerances.
export function checkPitch(part, mod) {
  const lines = mod.split(/\n\s*\(pad "/).slice(1);
  const points = new Map();
  for (const block of lines) {
    const [head, number, x, y] = block.match(/^(\d+)" [^\n]+\s+\(at ([-\d.]+) ([-\d.]+)/) ?? [];
    ok(head, 'pad position');
    const drill = block.match(/\(drill ([\d.]+)\)/);
    equal(part.pads[number].drill, drill ? Number(drill[1]) : null, 'drill');
    points.set(Number(number), {x:Number(x), y:Number(y)});
  }
  const distance = (a,b) => Math.hypot(a.x-b.x,a.y-b.y);
  for (const i of part.pins) {
    for (const j of part.pins) {
      const actual = distance(part.pads[i],part.pads[j]);
      const target = distance(points.get(i),points.get(j));
      ok(Math.abs(actual-target) < 0.0001, `pitch mismatch: ${part.path} pins ${i},${j}`);
    }
  }
}

export function verifyXml(xml) {
  const parts = [...xml.matchAll(/<comp ref="([^"]+)">([\s\S]*?)<\/comp>/g)];
  deepStrictEqual(parts.map(([,ref]) => ref).sort(), ['R1','R2','R3','R4','U1']);
  for (const [,ref,body] of parts) {
    const amp = ref === 'U1';
    match(body, amp ? /<value>LM2904<\/value>/ : /<value>10k<\/value>/);
    match(body, amp ? /<footprint>Package_DIP:DIP-8_W7\.62mm<\/footprint>/
      : /<footprint>Resistor_SMD:R_0603_1608Metric<\/footprint>/);
    match(body, amp ? /<field name="MPN">LM2904P<\/field>/
      : /<field name="MPN">RC0603FR-0710KL<\/field>/);
    const channel = ['R1','R2'].includes(ref) ? '/LEFT/' : '/RIGHT/';
    const path = amp ? '/' : channel;
    equal(body.match(/<sheetpath names="([^"]+)"/)?.[1], path, ref);
  }
  const nets = [];
  for (const [,name,body] of xml.matchAll(/<net\s+[^>]*?\bname="\/?([^"]+)"[^>]*>([\s\S]*?)<\/net>/g)) {
    const nodes = [...body.matchAll(/<node ref="([^"]+)" pin="([^"]+)"/g)]
      .map(([,ref,pin]) => `${ref}.${pin}`);
    nets.push(`${name} ${nodes.sort().join(' ')}`);
  }
  deepStrictEqual(nets.sort(), expected);
}
