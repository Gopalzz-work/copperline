// Fixed KiCad 10 test layout for two channels, one reused sheet and a dual op amp.
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { createHash } from 'node:crypto';
import { profile } from './kicad.mjs';
import { deepStrictEqual, equal, ok } from 'node:assert/strict';

const xy = (x,y) => `${Number((x*1.27).toFixed(3))} ${Number((y*1.27).toFixed(3))}`;
const style = '(stroke (width 0) (type default))';
const font = (size=1.27) => `(font (size ${size} ${size}))`;
const fx = `(effects ${font()})`;
const uid = name => {
  const h = createHash('sha256').update(`dual-trial:${name}`).digest('hex');
  return `${h.slice(0,8)}-${h.slice(8,12)}-4${h.slice(13,16)}-a${h.slice(17,20)}-${h.slice(20,32)}`;
};
const root = uid('root');
const channels = ['LEFT','RIGHT'];
const path = name => `/${root}/${uid(name)}`;
const property = (key,value,x,y,hidden=false) =>
  `(property "${key}" "${value}" (at ${xy(x,y)} 0) ${hidden?'(hide yes)':''} ${fx})`;
const item = (key,body) => `(${body} (uuid "${uid(key)}"))`;
const text = (name,value,x,y,size=1.4) => item(name,`text "${value}" (at ${xy(x,y)} 0) (effects ${font(size)} (justify left))`);
const wire = (x,y,a,b) => item(`wire:${x}:${y}:${a}:${b}`,`wire (pts (xy ${xy(x,y)}) (xy ${xy(a,b)})) ${style}`);
const dot = (x,y) => item(`dot:${x}:${y}`,`junction (at ${xy(x,y)}) (diameter 0) (color 0 0 0 0)`);
const label = (key,name,x,y,angle=0) => item(key,`label "${name}" (at ${xy(x,y)} ${angle}) (effects ${font()} (justify ${angle?'right':'left'} bottom))`);
const hier = (name,x,y,angle) => item(name,`hierarchical_label "${name}" (shape passive) (at ${xy(x,y)} ${angle}) (effects ${font()} (justify ${angle?'right':'left'}))`);

// Use installed symbols, not a hand-drawn substitute. Refuse unknown library formats.
function library(base, group, name, units) {
  const data = readFileSync(join(base,'symbols',`${group}.kicad_sym`),'utf8').replaceAll('\r','');
  const start = data.indexOf(`\n\t(symbol "${name}"\n`);
  const end = data.indexOf('\n\t)',start);
  ok(start >= 0 && end > start, `Missing ${group}:${name}`);
  const entry = data.slice(start,end+3);
  for (const [unit,numbers] of Object.entries(units)) {
    const block = entry.split(`(symbol "${name}_${unit}"`)[1]?.split('\n\t\t)')[0];
    ok(block, `${name} unit ${unit}`);
    deepStrictEqual([...block.matchAll(/\(number "(\d+)"/g)].map(m=>Number(m[1])).sort(),numbers);
  }
  return entry.replace(`(symbol "${name}"`,`(symbol "${group}:${name}"`);
}

function instance(ref,unit,lib,part,x,y,dx,dy,pins,refs) {
  const flag = ref.startsWith('#');
  const properties = [property('Reference',ref,x+dx,y+dy,flag),property('Value',part.value,x+dx,y+dy+2.5)];
  if (!flag) properties.push(property('Footprint',part.footprint,x,y,true),property('MPN',part.mpn,x,y,true));
  const ids = pins.map(n=>`(pin "${n}" (uuid "${uid(`${ref}:${unit}:${n}`)}"))`);
  const instances = refs.map(([p,r])=>`(path "${p}" (reference "${r}") (unit ${unit}))`);
  return `(symbol (lib_id "${lib}") (at ${xy(x,y)} 0) (unit ${unit}) (in_bom ${flag?'no':'yes'})
    (on_board ${flag?'no':'yes'}) (dnp no) (uuid "${uid(`${ref}:${unit}`)}")
    ${properties.join('\n')} ${ids.join(' ')} (instances (project "dual" ${instances.join(' ')})))`;
}

function page(id,title,symbols,objects) {
  return `(kicad_sch (version ${profile.schematic}) (generator "copperline_trial") (uuid "${id}") (paper "A4")
    (title_block (title "${title}") (company "Copperline / design trial") (rev "P1"))
    (lib_symbols ${symbols.join('\n')})\n${objects.join('\n')}
    ${id===root?'(sheet_instances (path "/" (page "1")))':''})\n`;
}

function divider(base,parts) {
  const objects = [text('child-title','Divider   /   one sheet, two independent instances',22,19,2.8),
    text('child-purpose','TOP and RETURN are shared rails. TAP is local to this channel.',22,27),
    text('child-ratio','Nominal unloaded ratio',118,60,1.8),text('child-formula','TAP = TOP x Rlower / (Rupper + Rlower) relative to RETURN.',118,67),
    text('child-test','For two equal resistors, expect half the applied voltage.',118,73),
    text('child-note','Editing this shared sheet changes both channels.',118,90,1.6),
    text('child-warning','Use a separate sheet for a different circuit.',118,96),
    hier('TOP',48,48,180),wire(48,48,78,48),wire(78,48,78,57),wire(78,63,78,76),
    dot(78,76),wire(78,76,104,76),hier('TAP',104,76,0),wire(78,76,78,89),
    wire(78,95,78,104),wire(78,104,48,104),hier('RETURN',48,104,180)];
  for (const [left,right,y] of [['R1','R3',60],['R2','R4',92]]) {
    equal(parts[left].mpn,parts[right].mpn);
    objects.push(instance(left,1,'Device:R',parts[left],78,y,6,-1,[1,2],[[path('LEFT'),left],[path('RIGHT'),right]]));
  }
  return page(uid('divider'),'Bias divider', [library(base,'Device','R',{'1_1':[1,2]})],objects);
}

function channel(objects,index,y,part,net) {
  const name = channels[index];
  const [top,bottom,positive,negative,output] = index===0 ? ['R1','R2',3,2,1] : ['R3','R4',5,6,7];
  const pin = (port,x,py,angle) => item(`${name}:${port}`,`pin "${port}" passive (at ${xy(x,py)} ${angle}) (effects ${font()} (justify ${angle?'left':'right'}))`);
  objects.push(`(sheet (at ${xy(36,y-12)}) (size ${xy(40,24)}) ${style} (fill (color 0 0 0 0)) (uuid "${uid(name)}")
    ${property('Sheetname',name,43,y-15)} ${property('Sheetfile','divider.kicad_sch',49,y+15)}
    ${pin('TOP',36,y-7,180)} ${pin('RETURN',36,y+7,180)} ${pin('TAP',76,y,0)}
    (instances (project "dual" (path "/${root}" (page "${index+2}")))))`,
    wire(23,y-7,36,y-7),label(`${name}v`,net(`${top}.1`),23,y-7),
    wire(23,y+7,36,y+7),label(`${name}g`,net(`${bottom}.2`),23,y+7),
    wire(76,y,104,y),label(`${name}bias`,net(`${top}.2`,`${bottom}.1`,`U1.${positive}`),84,y),
    instance('U1',index+1,'Amplifier_Operational:LM2904',part,110,y+2,0,-7,[positive,negative,output],[[`/${root}`,'U1']]),
    wire(104,y+4,98,y+4),wire(98,y+4,98,y+12),wire(98,y+12,125,y+12),wire(125,y+12,125,y+2),
    wire(116,y+2,125,y+2),dot(125,y+2),wire(125,y+2,143,y+2),
    label(`${name}out`,net(`U1.${negative}`,`U1.${output}`),143,y+2,180));
}

export function draw(base,{parts,graph}) {
  const net = (...pins) => {
    const value = graph.get(pins[0]);
    ok(value && /^[A-Z0-9_]+$/.test(value));
    for (const pin of pins) equal(graph.get(pin), value, `Fixed wire would short ${pin}`);
    return value;
  };
  const objects = [text('title','Dual buffer   /   repeated channels',18,16,2.8),
    text('scope','CONNECTIVITY TRIAL   /   NOT FOR FABRICATION',141,16,1.5),
    text('desc','Each divider feeds one voltage follower. U1A, U1B and U1C share a single eight-pin package.',18,24),
    text('supply','03   /   Common supply',158,37,1.9),
    text('external','The flags represent the external test supply.',158,44),
    text('package','U1   /   LM2904P, PDIP-8',158,109,1.7),
    text('a','A: pins 1, 2, 3     B: pins 5, 6, 7',158,115),
    text('p','Power: pin 8 to V5, pin 4 to GND',158,121)];
  for (const [i,y] of [53,103].entries()) {
    objects.push(text(`row${i}`,i===0?'01   /   Left bias and buffer':'02   /   Right bias and buffer',18,y-21,1.8));
    channel(objects,i,y,parts.U1,net);
  }
  objects.push(instance('U1',3,'Amplifier_Operational:LM2904',parts.U1,182,76,6,-2,[4,8],[[`/${root}`,'U1']]));
  for (const [num,y,py] of [[8,60,70],[4,92,82]]) {
    const ref = `#FLG0${num}`;
    objects.push(instance(ref,1,'power:PWR_FLAG',{value:'PWR_FLAG'},164,y,0,-7,[1],[[`/${root}`,ref]]),
      wire(164,y,180,y),wire(180,y,180,py),label(`supply${num}`,net(`U1.${num}`),171,y));
  }
  const libs = [library(base,'Amplifier_Operational','LM2904',{'1_1':[1,2,3],'2_1':[5,6,7],'3_1':[4,8]}),
    library(base,'power','PWR_FLAG',{'0_0':[1]})];
  return {'dual.kicad_sch':page(root,'Dual follower / connectivity only',libs,objects),
    'divider.kicad_sch':divider(base,parts),'dual.kicad_pro':'{}\n'};
}
