// The engine gets pins and no pads. Therefore a pad may go only if its pin
// stays. Compare the pads of each part with its pins, in a build and in an
// export. tscircuit gives no message about a pad without a pin.
import { refuse } from './errors.mjs';

export const PIN_NUMBER = /^(?:pin)?0*(\d+)$/i;
// tscircuit gives this name to a hole without a name, as its first hint.
const NO_HINT = /^(?:unnamed_platedhole\d+)?$/;
const PADS = ['pcb_smtpad', 'pcb_plated_hole'];
const EXPOSED = ['thermalpad', 'EP'];
const recovery = 'Write each pin of the footprint in the design. A chip gets ' +
  'only the pins in pinLabels or schPinArrangement, if it has one of these.';

/** Each record that another one refers to, or a refusal. */
function resolver(records) {
  const maps = new Map();
  return (row, field) => {
    const id = row[field];
    if (id === undefined || id === null) return undefined;
    if (!maps.has(field)) {
      const type = field.slice(0, -'_id'.length);
      maps.set(field, new Map(records.filter(item => item.type === type)
        .map(item => [item[field], item])));
    }
    const found = maps.get(field).get(id);
    if (!found) {
      refuse('missing_reference', `${row.type} refers to unknown ${id}.`);
    }
    return found;
  };
}

/** A pad and the pin that tscircuit gave it. The hints must agree. */
function checkPin(hints, port, part, name) {
  if (part && port.source_component_id !== part.source_component_id) {
    refuse('unmapped_pad', `${name(part)} has a pad ${JSON.stringify(hints)} ` +
      'with a pin of another part.', recovery);
  }
  const other = hints.map(hint => PIN_NUMBER.exec(hint)?.[1])
    .find(number => number !== undefined && Number(number) !== port.pin_number);
  if (other !== undefined) {
    refuse('unmapped_pad', `${part ? name(part) : 'A part'} has a pad ` +
      `${JSON.stringify(hints)} that tscircuit gives to pin ` +
      `${port.pin_number} (${port.name}).`,
    'Give the pad and the pin the same number, or remove the wrong hint.');
  }
}

/**
 * tscircuit itself gives the exposed pad of its footprints the number after
 * the last one, if the design has no pinLabels. With pinLabels it does not,
 * although the design states this pin. Then the pin is certain if each other
 * pad has its pin, without a gap in the numbers.
 */
function exposedPin(lost, pads, open) {
  const numbers = new Set(pads.map(({ port }) => port?.pin_number)
    .filter(Boolean));
  const next = numbers.size + 1;
  return lost.length === 1 && lost[0].hints.includes('thermalpad') &&
    lost[0].hints.every(hint => EXPOSED.includes(hint)) &&
    open.length === 1 && open[0].pin_number === next &&
    Math.max(...numbers) < next ? next : undefined;
}

function refusePads(lost, open, path) {
  const pins = open.map(port => `${port.pin_number} (${port.name})`);
  const [{ hints }] = lost;
  const texts = lost.map(pad => JSON.stringify(pad.hints)).join(', ');
  const number = hints.map(hint => PIN_NUMBER.exec(hint)?.[1]).find(Boolean) ??
    open[0]?.pin_number ?? 'N';
  const named = PIN_NUMBER.test(hints[0]) ? `pin${number}: 'NAME'`
    : `pin${number}: ['NAME', '${hints[0]}']`;
  refuse('unmapped_pad', `${path} has ${lost.length} pad(s) without a pin, ` +
    `with the hints ${texts}. tscircuit loses them silently. ` +
    (pins.length > 0 ? `Pins without a pad: ${pins.join(', ')}. ` : '') +
    `Give the pin the hint of the pad, for example pinLabels={{ ${named} }}, ` +
    'and list the pin in schPinArrangement if the part has one. In your own ' +
    'footprint you can also write the pin number in portHints. If the pad ' +
    'has no electrical function, remove its hints and its name.', recovery);
}

const warn = (reason, message) => ({ reason, message });

/** One part: refuse a lost pad, and tell what else does not agree. */
function checkPart(path, pads, ports, result) {
  const used = new Set(pads.map(({ port }) => port).filter(Boolean));
  const open = ports.filter(port => !used.has(port));
  const free = pads.filter(({ port }) => !port);
  const lost = free.filter(({ hints }) => hints.length > 0);
  if (lost.length > 0) {
    const pin = exposedPin(lost, pads, open);
    if (pin === undefined) refusePads(lost, open, path);
    result.assumptions.push(
      { component: path, assumption: 'exposed_pad', pin });
  }
  const blank = free.length - lost.length;
  if (blank > 0) {
    result.warnings.push(warn('pad_without_pin', `${path} has ${blank} ` +
      'pad(s) without a pin and without portHints. The result does not have ' +
      'them. If a pad is not only mechanical, give it a pin.'));
  }
  // An accepted exposed pad belongs to the only open pin.
  if (open.length > 0 && lost.length === 0) {
    result.warnings.push(warn('pin_without_pad', `${path} has no pad for ` +
      `pin(s) ${open.map(port => `${port.pin_number} (${port.name})`)
        .join(', ')}. The footprint and the pins do not agree.`));
  }
}

/**
 * parts and ports are the source records with their IDs from the builder.
 * pathOf gives the path of a part. A part without a pcb_component is not
 * checked, because the document says nothing about its pads.
 */
export function checkPads(records, pathOf) {
  const follow = resolver(records);
  const result = { warnings: [], assumptions: [] };
  const pads = new Map();
  for (const row of records) {
    // A drawing of something that the document does not have means a loss.
    const part = follow(row, 'source_component_id');
    follow(row, 'source_port_id');
    follow(row, 'source_net_id');
    if (row.type === 'pcb_component' && part && !pads.has(part)) {
      pads.set(part, []);
    }
  }
  const nameOf = part => pathOf(part.source_component_id);
  for (const row of records.filter(({ type }) => PADS.includes(type))) {
    const component = follow(row, 'pcb_component_id');
    const part = component && follow(component, 'source_component_id');
    const pin = follow(row, 'pcb_port_id');
    const port = pin && follow(pin, 'source_port_id');
    const given = Array.isArray(row.port_hints) ? row.port_hints : [];
    const hints = given.map(hint => String(hint).trim())
      .filter(hint => !NO_HINT.test(hint));
    if (port) checkPin(hints, port, part, nameOf);
    // tscircuit writes the name of a hole as its first hint. A hole on the
    // board with only a name is a mounting hole.
    const mount = row.type === 'pcb_plated_hole' && given.length === 1;
    if (part) {
      pads.get(part).push({ hints, port });
    } else if (port || (hints.length > 0 && !mount)) {
      refuse('unmapped_pad', `A pad ${JSON.stringify(hints)} is on no part. ` +
        (port ? `tscircuit gives it to a pin ${port.name}.`
          : 'It has no pin.'), 'Put the pad in the footprint of a part.');
    }
  }
  const pins = Map.groupBy(records.filter(row => row.type === 'source_port'),
    row => row.source_component_id);
  for (const [part, own] of pads) {
    checkPart(nameOf(part), own, pins.get(part.source_component_id) ?? [],
      result);
  }
  return result;
}
