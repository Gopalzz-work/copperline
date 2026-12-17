// Fixed placement experiment. This is not a general schematic layout solver.
import { createHash } from 'node:crypto';
import { profile } from './kicad.mjs';
import { panel } from './panel.mjs';

const mm = n => Number((n * 1.27).toFixed(3));
const xy = (x, y) => `${mm(x)} ${mm(y)}`;
const font = (size = 1.27, bold = false) => `(font (size ${size} ${size}) (bold ${bold ? 'yes' : 'no'}))`;
function id(key) {
  const h = createHash('sha256').update(`panel-trial/${key}`).digest('hex');
  return `${h.slice(0,8)}-${h.slice(8,12)}-4${h.slice(13,16)}-a${h.slice(17,20)}-${h.slice(20,32)}`;
}
const prop = (key, value, x, y) => `(property "${key}" "${value}" (at ${xy(x,y)} 0) (effects ${font()}))`;
const stroke = '(stroke (width 0) (type default))';
const root = id('root');
const values = new Map(panel.map(([ref, value]) => [ref, value]));

export function sheet(pinList) {
  const pins = new Map(pinList.map(line => line.split(' ')));
  const seen = new Set();
  const library = [];
  const objects = [];
  const add = (key, body) => objects.push(`(${body} (uuid "${id(key)}"))`);
  function net(node) {
    const name = pins.get(node);
    if (!name || !/^[A-Za-z0-9_]+$/.test(name)) throw Error(`Missing or unsupported net at ${node}`);
    seen.add(node);
    return name;
  }
  function link(nodes, x1, y1, x2, y2, labelX = x1) {
    const [first, ...others] = nodes.split(' ');
    const name = net(first);
    if (others.some(node => net(node) !== name)) throw Error(`Layout cannot join ${nodes}`);
    add(`wire/${nodes}`, `wire (pts (xy ${xy(x1,y1)}) (xy ${xy(x2,y2)})) ${stroke}`);
    add(`label/${nodes}`, `label "${name}" (at ${xy(labelX,y1)} 0) (effects ${font()} (justify left bottom))`);
  }
  function note(key, text, x, y, size = 1.3, bold = false) {
    add(`note/${key}`, `text "${text}" (at ${xy(x,y)} 0) (effects ${font(size,bold)} (justify left))`);
  }
  function symbol(ref, x, y, w, h, contacts, shape = 'box') {
    const name = `Panel_${ref}`;
    const prefix = ref.replace(/\d+$/, '');
    const small = shape !== 'box';
    const dx = small ? 5 : 0;
    const dy = small ? 0 : -h - 5;
    const draw = shape === 'probe' ? `(circle (center 0 0) (radius 1.27) ${stroke} (fill (type none)))`
      : `(rectangle (start ${xy(-w,h)}) (end ${xy(w,-h)}) ${stroke} (fill (type background)))`;
    const terminals = contacts.map(([px, py, angle, pinName, kind = 'passive'], i) =>
      `(pin ${kind} line (at ${xy(px,py)} ${angle}) (length ${mm(small ? 2 : 4)}) (name "${pinName}" (effects ${font(1.1)})) (number "${i+1}" (effects ${font(1.0)})))`);
    library.push(`(symbol "Trial:${name}" (pin_names (offset 1.016) ${small ? '(hide yes)' : ''}) ${small ? '(pin_numbers (hide yes))' : ''}
      (in_bom yes) (on_board yes) ${prop('Reference',prefix,0,h+4)} ${prop('Value',values.get(ref),0,h+2)}
      (symbol "${name}_0_1" ${draw}) (symbol "${name}_1_1" ${terminals.join('\n')}))`);
    const pinIds = contacts.map((_, i) => `(pin "${i+1}" (uuid "${id(`${ref}.${i+1}`)}"))`);
    objects.push(`(symbol (lib_id "Trial:${name}") (at ${xy(x,y)} 0) (unit 1) (in_bom yes) (on_board yes) (dnp no)
      (uuid "${id(ref)}") ${prop('Reference',ref,x+dx,y+dy)} ${prop('Value',values.get(ref),x+dx,y+dy+2.5)}
      ${pinIds.join(' ')} (instances (project "panel" (path "/${root}" (reference "${ref}") (unit 1)))))`);
  }
  note('title','PANEL  /  Stepper control and travel limits',16,15,2.8,true);
  note('warning','FUNCTIONAL MODEL   /   NOT FOR FABRICATION',148,15,1.5,true);
  note('power','01   /   POWER DISTRIBUTION',16,24,1.65,true);
  symbol('J1',24,40,5,7,[[9,4,180,'24V','power_out'],[9,-4,180,'RTN']]);
  symbol('U1',63,40,10,7,[[-14,4,0,'VIN','power_in'],[-14,-4,0,'RTN'],[14,4,180,'OUT','power_out']]);
  link('J1.1 U1.1',33,36,49,36,37);
  link('J1.2 U1.2',33,44,49,44,37);
  for (const [ref, y] of [['TP1',36], ['TP2',44]]) {
    symbol(ref,101,y,1,1,[[-3,0,0,'~']], 'probe');
    link(ref === 'TP1' ? 'U1.3 TP1.1' : 'TP2.1',ref === 'TP1' ? 77 : 86,y,98,y,86);
  }
  note('rails','J1.1   /   External 24 V source to U1 and U3.       V5   /   Logic and pull-ups.',121,34,1.4,true);
  note('probes','Check V5 at TP1 relative to TP2 before enabling the controller.',121,39);
  note('scope','Abstract modules only. Protection, ratings and footprints are not specified.',121,44);
  note('inputs','02   /   TRAVEL LIMITS',16,58,1.65,true);
  note('control','03   /   COMMAND',84,58,1.65,true);
  note('drive','04   /   MOTOR DRIVE',136,58,1.65,true);
  symbol('J2',24,95,5,13,[[9,10,180,'A'],[9,0,180,'RTN'],[9,-10,180,'B']]);
  link('J2.2',33,95,40,95,40);
  symbol('U2',97,89,9,19,[[-13,16,0,'VDD','power_in'],[-13,11,0,'RTN'],[-13,4,0,'IN A','input'],[-13,-16,0,'IN B','input'],[13,0,180,'STEP','output'],[13,-10,180,'DIR','output']]);
  symbol('U3',150,89,10,19,[[-14,16,0,'VM','power_in'],[-14,11,0,'RTN'],[-14,0,0,'STEP','input'],[-14,-10,0,'DIR','input'],[14,4,180,'A1','output'],[14,-2,180,'A2','output'],[14,-8,180,'B1','output'],[14,-14,180,'B2','output']]);
  symbol('J3',203,94,6,13,[[-10,9,0,'A1'],[-10,3,0,'A2'],[-10,-3,0,'B1'],[-10,-9,0,'B2']]);
  for (const [ref, x] of [['U2',84], ['U3',136]]) {
    link(`${ref}.1`,x-12,73,x,73);
    link(`${ref}.2`,x-12,78,x,78);
  }
  for (const [i,x,y] of [[0,47,85],[1,58,105]]) {
    const resistor = `R${i+1}`;
    const probe = `TP${i+3}`;
    symbol(resistor,x,y-9,1,2,[[0,4,270,'~'],[0,-4,90,'~']], 'resistor');
    symbol(probe,68,y+8,1,1,[[0,3,270,'~']], 'probe');
    link(`${resistor}.1`,x,y-17,x,y-13);
    link(`J2.${1+2*i} ${resistor}.2 ${probe}.1 U2.${i+3}`,33,y,84,y,35);
    for (const [sx,sy] of [[x,y-5],[68,y+5]]) {
      add(`tap/${sx}/${sy}`,`wire (pts (xy ${xy(sx,sy)}) (xy ${xy(sx,y)})) ${stroke}`);
      add(`dot/${sx}/${y}`,`junction (at ${xy(sx,y)}) (diameter 0) (color 0 0 0 0)`);
    }
    link(`U2.${5+i} U3.${3+i}`,110,89+i*10,136,89+i*10,118);
  }
  for (let i=0; i<4; i++) link(`U3.${5+i} J3.${1+i}`,164,85+i*6,193,85+i*6,174);
  note('contacts','J2   /   Dry contacts close to pin 2 (GND).',16,121,1.35,true);
  note('states','Open = high. Closed = low. Check A at TP3 and B at TP4.',16,126);
  note('commands','U2   /   STEP and DIR are separate commands.',91,121,1.35,true);
  note('motor','J3   /   Winding A: pins 1–2. Winding B: pins 3–4.',150,121,1.35,true);
  note('harness','Verify the mating view before connecting the motor.',150,126);
  if (pins.size !== pinList.length || seen.size !== pins.size) throw Error('Unexpected or duplicate pin');
  const sch = `(kicad_sch (version ${profile.schematic}) (generator "copperline_trial") (uuid "${root}") (paper "A4")
    (title_block (title "Panel interface / connectivity trial") (rev "P1") (company "Copperline"))
    (lib_symbols ${library.join('\n')})\n${objects.join('\n')}
    (sheet_instances (path "/" (page "1"))))\n`;
  const lib = `(kicad_symbol_lib (version ${profile.symbol}) (generator "copperline_trial")\n${library.join('\n').replaceAll('"Trial:Panel_', '"Panel_')})\n`;
  return {sch, lib};
}
