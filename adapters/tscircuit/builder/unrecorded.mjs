// tscircuit drops a property that it does not know, and some that it knows,
// without a message. Name each one of a part, a net or a trace, except the
// properties below.
import { nameOf } from './complete.mjs';
import { losesLabel } from './pins.mjs';

// Properties with a record, from a build with and without each of them.
const RECORDED = ['name', 'displayName', 'supplierPartNumbers', 'mpn', 'mfn',
  'manufacturerPartNumber', 'pinAttributes', 'connections', 'resistance',
  'maxResistance', 'capacitance', 'maxVoltageRating', 'polarized',
  'maxDecouplingTraceLength', 'inductance', 'maxCurrentRating', 'frequency',
  'loadCapacitance', 'avalanche', 'photo', 'color', 'wavelength',
  'channelType', 'mosfetMode', 'type', 'currentRating', 'voltageRating',
  'gender', 'pinCount', 'footprintVariant', 'padShape', 'padDiameter',
  'holeDiameter', 'spiceModel'];
// The report has the name of the symbol, which states these.
const DRAWN = ['symbol', 'symbolName', 'variant', 'schottky', 'zener',
  'standard', 'isNormallyClosed', 'spst', 'spdt', 'dpst', 'dpdt',
  'noSchematicRepresentation', 'showPinAliases'];
// Position, shape and text. docs/tscircuit-adapter.md lists them as lost.
const LAYOUT = ['footprint', 'cadModel', 'layer', 'isSmt', 'relative',
  'allowOffBoard', 'obstructsWithinBounds', 'showAsTranslucentModel',
  'shouldBeOnEdgeOfBoard', 'pitch', 'doubleRow', 'rightAngle',
  'platedDiameter', 'connectsFromAbove', 'connectsFromBelow',
  'showSilkscreenPinLabels', 'facingDirection', 'kicadFootprintMetadata',
  'kicadSymbolMetadata', 'datasheetUrl', 'children', 'key', 'withouthole'];
// connections.mjs, pins.mjs and dropped.mjs decide about these.
const CHECKED = ['noConnect', 'pinLabels', 'pullupFor', 'pullupTo',
  'pulldownFor', 'pulldownTo', 'decouplingFor', 'decouplingTo', 'bypassFor',
  'bypassTo', 'connectsTo', 'internallyConnectedPins',
  'externallyConnectedPins', 'bridgedPins', 'bridged', 'doNotPlace',
  'bomDisabled'];
const KNOWN = new Set([...RECORDED, ...DRAWN, ...LAYOUT, ...CHECKED]);
const KNOWN_FORM = /^(?:sch|pcb|sim)[A-Z]/;
// These have a record or a symbol only on other parts.
const LOST = { Battery: ['standard'] };
const ONLY = { voltage: 'PowerSource' };

// All properties of @tscircuit/props 0.0.755 for a net and a trace. A trace has
// only one electrical property, its ends.
const OTHER = {
  Net: new Set(['key', 'children', 'name', 'connectsTo', 'routingPhaseIndex',
    'highlightColor', 'isPowerNet', 'isGroundNet', 'nominalTraceWidth',
    'minTraceClearance']),
  Trace: new Set(['key', 'children', 'name', 'displayName', 'from', 'to',
    'path', 'connectsTo', 'thickness', 'width', 'schematicRouteHints',
    'routingPhaseIndex', 'highlightColor', 'maxLength', 'maxViaCount']),
};

const isSet = value => value !== undefined && value !== null &&
  value !== false;

function lostProperties(component) {
  const { componentName: kind, props } = component;
  const known = name => KNOWN.has(name) || KNOWN_FORM.test(name) ||
    ONLY[name] === kind;
  if (OTHER[kind]) {
    return Object.keys(props).filter(name => isSet(props[name]) &&
      !OTHER[kind].has(name) && !KNOWN_FORM.test(name));
  }
  return Object.keys(props).filter(name => isSet(props[name]) &&
    (!known(name) || LOST[kind]?.includes(name)));
}

/** tscircuit removes an attribute that it does not know. */
function lostAttributes({ props, _parsedProps: parsed }) {
  return Object.entries(props.pinAttributes ?? {}).flatMap(([pin, given]) =>
    Object.keys(given ?? {}).filter(name => isSet(given[name]) &&
      (name === 'requiredVoltageTolerance' ||
        parsed.pinAttributes?.[pin]?.[name] === undefined))
      .map(name => `pinAttributes.${pin}.${name}`));
}

function lost(component) {
  if (OTHER[component.componentName]) return lostProperties(component);
  if (!component.source_component_id || component.componentName === 'Port') {
    return [];
  }
  return [...lostProperties(component), ...lostAttributes(component),
    ...losesLabel(component) ? ['pinLabels'] : []];
}

/** Write a line for each value without a record. adapter.mjs reads them. */
export function reportUnrecorded(component, path = '') {
  const top = !component.parent || component.parent === component.root;
  const own = `${path}/${nameOf(component)}`;
  for (const property of lost(component)) {
    const [owner, name] = [top ? '/' : own, property]
      .map(text => text.replace(/\s/g, '_'));
    process.stderr.write(`copperline-unrecorded: ${owner} ${name}\n`);
  }
  const inside = top || !component.props?.name ? path : own;
  for (const child of component.children ?? []) reportUnrecorded(child, inside);
}
