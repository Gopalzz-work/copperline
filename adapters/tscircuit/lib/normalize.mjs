// Convert tscircuit Circuit JSON to the records that docs/circuit-json.md
// accepts. Each change is a named rule in the result. Anything without a rule
// is refused here or passed through, so that the engine can refuse it.
import { decide } from './decisions.mjs';
import { droppedMeaning } from './dropped.mjs';
import { AdapterError, refuse } from './errors.mjs';
import { PIN_NUMBER, checkPads } from './pads.mjs';

const ROOT_ID = '@root';
const MAX_ID = 63;
const NAME = /^[A-Za-z0-9_+-]+$/;
const KEY = 'subcircuit_connectivity_map_key';
const ELECTRICAL = ['source_group', 'source_component', 'source_port',
  'source_net', 'source_trace'];
// tscircuit writes NaN as null and reports no error for a value it cannot read.
const VALUES = { simple_resistor: 'resistance', simple_capacitor: 'capacitance',
  simple_inductor: 'inductance', simple_crystal: 'frequency' };

export function diagnostics(records) {
  const typed = Array.isArray(records)
    ? records.filter(row => typeof row?.type === 'string') : [];
  return {
    // tscircuit writes error_type also in source_property_ignored_warning.
    errors: typed.filter(row => row.type.includes('error') ||
      ('error_type' in row && !row.type.endsWith('_warning'))),
    warnings: typed.filter(row => row.type.endsWith('_warning')),
  };
}

function checkDocument(records) {
  if (!Array.isArray(records) ||
      records.some(row => typeof row?.type !== 'string')) {
    refuse('invalid_document', 'The document is not an array of records.');
  }
  const { errors } = diagnostics(records);
  if (errors.length > 0) {
    throw new AdapterError('builder_failed', 'builder_error',
      `The builder reported ${errors.length} error(s): ` +
      `${errors[0].message ?? errors[0].type}`);
  }
}

/** Sort the records by type. Count each record that a rule removes. */
function classify(records, count) {
  const byType = Object.fromEntries(ELECTRICAL.map(type => [type, []]));
  for (const record of records) {
    const decision = decide(record.type);
    if (decision === 'exported') {
      byType[record.type].push({ ...record });
    } else if (decision === 'dropped') {
      count(`drop_record:${record.type}`);
    } else {
      refuse('unsupported_construct',
        `The record type ${record.type} is not supported.`);
    }
  }
  return byType;
}

function checkName(name, what) {
  if (typeof name !== 'string' || !NAME.test(name) ||
      name.startsWith('unnamed_')) {
    refuse('invalid_name', `${what} needs an explicit name with only letters, ` +
      `digits, "_", "+" and "-": ${JSON.stringify(name)}.`);
  }
  return name;
}

function identity(parts) {
  const id = parts.join('.');
  if (id.length > MAX_ID) {
    refuse('limit_exceeded', `The identity ${id} is longer than ${MAX_ID}.`);
  }
  return id;
}

/** Index records by ID. Refuse a missing or repeated ID. */
function index(rows, field) {
  const map = new Map();
  for (const row of rows) {
    const id = row[field];
    if (typeof id !== 'string' || id === '' || map.has(id)) {
      refuse('duplicate_identity', `${field} is missing or repeated: ${id}.`);
    }
    map.set(id, row);
  }
  return map;
}

function lookup(map, id, what) {
  const found = map.get(id);
  if (!found) refuse('missing_reference', `${what} refers to unknown ${id}.`);
  return found;
}

/** Path names from the root for each group. The root has no names. */
function groupPaths(groups) {
  const byId = index(groups, 'source_group_id');
  const roots = groups.filter(group => group.parent_source_group_id == null);
  if (roots.length !== 1) {
    refuse('unsupported_hierarchy',
      `The design needs one root group and has ${roots.length}.`);
  }
  const paths = new Map([[roots[0].source_group_id, []]]);
  for (const group of groups) {
    const names = [];
    let current = group;
    while (current !== roots[0]) {
      if (names.length > groups.length) {
        refuse('unsupported_hierarchy', 'The groups contain a loop.');
      }
      if (current.was_automatically_named || current.name === undefined) {
        refuse('unsupported_hierarchy', 'Each group and subcircuit needs an ' +
          'explicit name, because the name is part of the identity.');
      }
      names.unshift(checkName(current.name, 'A group'));
      current = lookup(byId, current.parent_source_group_id, 'A group');
    }
    paths.set(group.source_group_id, names);
  }
  return { paths, root: roots[0] };
}

/** Return the path names of the owner of each net. */
function renameSubcircuits(byType, paths) {
  const owners = new Map();
  const scopes = new Map();
  for (const group of byType.source_group) {
    const id = group.subcircuit_id;
    if (id == null) continue;
    if (owners.has(id)) {
      refuse('unsupported_hierarchy', `Two groups state subcircuit ${id}.`);
    }
    owners.set(id, paths.get(group.source_group_id));
  }
  for (const rows of Object.values(byType)) {
    for (const row of rows) {
      for (const field of ['subcircuit_id', 'parent_subcircuit_id']) {
        if (row[field] == null) continue;
        const names = lookup(owners, row[field], row.type);
        if (field === 'subcircuit_id') scopes.set(row, names);
        row[field] = groupId(names);
      }
    }
  }
  return scopes;
}

const groupId = names => names.length === 0 ? ROOT_ID : identity(names);

function checkValues(byType) {
  for (const row of Object.values(byType).flat()) {
    for (const [field, value] of Object.entries(row)) {
      if (value === null) {
        refuse('invalid_value', `${row.type} ${row.name ?? ''} has no usable ` +
          `value for ${field}. The builder could not read it.`);
      }
    }
  }
  for (const part of byType.source_component) {
    const field = VALUES[part.ftype];
    if (field && !Number.isFinite(part[field])) {
      refuse('invalid_value', `${part.name} has no valid ${field}.`);
    }
    if ((part.internally_connected_source_port_ids ?? []).length > 0) {
      refuse('unsupported_construct',
        `${part.name} connects pins internally. The engine cannot express it.`);
    }
  }
}

function renameComponents(components, paths) {
  for (const part of components) {
    const names = paths.get(part.source_group_id);
    if (!names) {
      refuse('missing_reference', `${part.name} has an unknown group.`);
    }
    part.source_component_id =
      identity([...names, checkName(part.name, 'A part')]);
    part.source_group_id = groupId(names);
  }
}

function renamePorts(ports, components) {
  for (const port of ports) {
    const part = lookup(components, port.source_component_id, 'A pin');
    const number = port.pin_number;
    const hints = Array.isArray(port.port_hints) ? port.port_hints : [];
    if (!Number.isInteger(number) || number < 1) {
      refuse('unmapped_pin',
        `${part.name} pin ${port.name} has no physical pin number.`);
    }
    // Each label that is a pin number must be this number, or the label is the
    // name of another pin.
    const read = labels => labels.map(label => PIN_NUMBER.exec(label)?.[1])
      .filter(Boolean);
    if (read(hints).length === 0 ||
        read([port.name, ...hints]).some(label => label !== String(number))) {
      refuse('unmapped_pin', `${part.name} pin ${number} does not agree with ` +
        `its name ${port.name} and its hints ${JSON.stringify(hints)}.`);
    }
    port.source_component_id = part.source_component_id;
    port.source_port_id = identity([part.source_component_id, number]);
  }
}

function renameNets(nets, scopes) {
  for (const net of nets) {
    const scope = scopes.get(net);
    if (!scope) {
      refuse('missing_reference', `Net ${net.name} has no owner.`);
    }
    if ((net.member_source_group_ids ?? []).length > 0) {
      refuse('unsupported_construct', `Net ${net.name} lists member groups.`);
    }
    const names = [...scope, checkName(net.name, 'A net')];
    net.source_net_id = identity(names);
    if (scope.length > 0) net.name = `/${names.join('/')}`;
  }
}

/** Each supported trace joins one pin to one net. Return pin to net. */
function renameTraces(traces, ports, nets) {
  const joined = new Map();
  for (const trace of traces) {
    const pins = trace.connected_source_port_ids ?? [];
    const ends = trace.connected_source_net_ids ?? [];
    const label = trace.display_name ?? trace.source_trace_id;
    if (pins.length !== 1 || ends.length !== 1) {
      refuse('unsupported_connection', `Trace "${label}" must connect one ` +
        'pin to one named net.', 'Connect each pin to a net, for example ' +
        'to="net.NAME".');
    }
    const port = ports.get(pins[0]);
    if (!port) refuse('unmapped_pin', `Trace "${label}" has an unknown pin.`);
    const net = lookup(nets, ends[0], `Trace "${label}"`);
    if (joined.has(port)) {
      refuse('unsupported_connection',
        `Pin ${port.source_port_id} has more than one trace.`);
    }
    if (trace[KEY] !== net[KEY]) {
      refuse('connectivity_mismatch',
        `The builder joins trace "${label}" to another net than ${net.name}.`);
    }
    joined.set(port, net);
    trace.source_trace_id = port.source_port_id;
    trace.connected_source_port_ids = [port.source_port_id];
    trace.connected_source_net_ids = [net.source_net_id];
  }
  return joined;
}

/** The builder states the connectivity again as net keys. Both must agree. */
function checkConnectivity(ports, nets, joined) {
  const keys = nets.map(net => net[KEY]).filter(key => key !== undefined);
  if (new Set(keys).size !== keys.length) {
    refuse('connectivity_mismatch', 'The builder joins two nets.');
  }
  for (const port of ports) {
    if (port[KEY] !== joined.get(port)?.[KEY]) {
      refuse('connectivity_mismatch', `The builder and the traces disagree ` +
        `about pin ${port.source_port_id}.`);
    }
    const [open, needed] = [port.do_not_connect, port.must_be_connected];
    if (joined.has(port) ? open : needed) {
      refuse('unsupported_connection', `Pin ${port.source_port_id} ` +
        (joined.has(port) ? 'must stay open, but it has a connection.'
          : 'must be connected, but it is open.'));
    }
  }
}

const hasOnly = (value, keys) => typeof value === 'object' && value !== null &&
  Object.keys(value).sort().join() === [...keys].sort().join();

/** Apply the explicit graphical units. The part stays one physical part. */
function applyUnits(document, components, ports) {
  if (document === undefined) return [];
  const bad = message => refuse('invalid_unit_mapping', message,
    'Correct the unit mapping file. See docs/tscircuit-adapter.md.');
  if (!hasOnly(document, ['schema', 'components']) ||
      document.schema !== 'copperline.unit-mapping.v1' ||
      !Array.isArray(document.components)) {
    bad('The unit mapping file has the wrong form.');
  }
  const records = [];
  for (const entry of document.components) {
    if (!hasOnly(entry, ['component', 'units']) ||
        !Array.isArray(entry.units) || entry.units.length === 0) {
      bad('A unit mapping entry has the wrong form.');
    }
    const part = components.find(row => partPath(row) === entry.component);
    if (!part || part.unit_count !== undefined) {
      bad(`${entry.component} is unknown or has two mappings.`);
    }
    const open = new Set(ports.filter(port => port.source_component_id ===
      part.source_component_id).map(port => port.pin_number));
    for (const [position, unit] of entry.units.entries()) {
      if (!hasOnly(unit, ['unit', 'pins']) || unit.unit !== position + 1 ||
          !Array.isArray(unit.pins) || unit.pins.length === 0) {
        bad(`${entry.component} needs units 1, 2, ... in order with pins.`);
      }
      for (const pin of unit.pins) {
        if (!open.delete(pin)) {
          bad(`${entry.component} pin ${pin} is unknown or in two units.`);
        }
      }
    }
    if (open.size > 0) {
      refuse('unmapped_pin', `${entry.component} has no unit for pin(s) ` +
        `${[...open].join(', ')}.`);
    }
    part.unit_count = entry.units.length;
    records.push({ type: 'copperline_unit_mapping',
      source_component_id: part.source_component_id, units: entry.units });
  }
  return records;
}

const partPath = part => `/${part.source_component_id.replaceAll('.', '/')}`;

/** Return { records, report, warnings } or throw AdapterError. */
export function normalize(source, units) {
  checkDocument(source);
  const counts = new Map();
  const count = rule => counts.set(rule, (counts.get(rule) ?? 0) + 1);
  const byType = classify(source, count);
  const { source_group: groups, source_component: parts, source_port: ports,
    source_net: nets, source_trace: traces } = byType;
  const rawParts = index(parts, 'source_component_id');
  const rawPorts = index(ports, 'source_port_id');
  const rawNets = index(nets, 'source_net_id');
  index(traces, 'source_trace_id');
  const { paths, root } = groupPaths(groups);
  if (root.name === undefined) {
    root.name = 'root';
    count('name_root_group');
  }
  checkValues(byType);
  const scopes = renameSubcircuits(byType, paths);
  renameComponents(parts, paths);
  renamePorts(ports, rawParts);
  renameNets(nets, scopes);
  for (const group of groups) {
    if (group !== root) {
      group.parent_source_group_id =
        groupId(paths.get(group.parent_source_group_id));
    }
  }
  for (const group of groups) {
    group.source_group_id = groupId(paths.get(group.source_group_id));
  }
  // Two sibling blocks, nets or pins with one name must never become one.
  // A trace gets the ID of its pin, and a pin has one trace.
  for (const type of ['source_group', 'source_component', 'source_port',
    'source_net']) index(byType[type], `${type}_id`);
  const joined = renameTraces(traces, rawPorts, rawNets);
  checkConnectivity(ports, nets, joined);
  const pathOf = id =>
    (rawParts.has(id) ? partPath(rawParts.get(id)) : undefined);
  const { placed, warnings, ...lost } = droppedMeaning(source, pathOf);
  const pads = checkPads(source, pathOf);
  const mappings = applyUnits(units, parts, ports);
  const drop = (rows, field) => {
    for (const row of rows) {
      if (!(field in row)) continue;
      delete row[field];
      count(`drop_field:${row.type}.${field}`);
    }
  };
  drop([...ports, ...nets, ...traces], KEY);
  drop(parts, 'symbol_display_value');
  const records = [];
  for (const type of ELECTRICAL) {
    for (const row of byType[type]) count('path_identity');
    records.push(...byType[type].sort((a, b) =>
      a[`${type}_id`] < b[`${type}_id`] ? -1 : 1));
  }
  for (const net of nets) if (net.name.startsWith('/')) count('scoped_net_name');
  for (const mapping of mappings) count('unit_mapping');
  return {
    records: [...records, ...mappings.sort((a, b) =>
      a.source_component_id < b.source_component_id ? -1 : 1)],
    report: {
      rules: [...counts].sort(([a], [b]) => (a < b ? -1 : 1))
        .map(([rule, total]) => ({ rule, count: total })),
      assumptions: [
        ...parts.filter(part => part.ftype === 'simple_chip' &&
          part.unit_count === undefined)
          .map(part => ({ component: partPath(part), assumption: 'one_unit' })),
        ...parts.filter(part => !placed.has(partPath(part)))
          .map(part => ({ component: partPath(part), assumption: 'fitted' })),
        ...pads.assumptions],
      no_connects: ports.filter(port => port.do_not_connect).map(port => ({
        component: partPath(port), pin: port.pin_number })),
      ...lost,
    },
    warnings: [...warnings, ...pads.warnings],
  };
}
