// tscircuit can lose a part of a design without a message. Prove the opposite:
// everything that React made is in the design, and everything in the design
// that the engine reads has a record in the output.

// Kinds that only draw, place or route. The engine has no field for them, and
// docs/tscircuit-adapter.md lists them as lost. Another kind needs a record.
const LAYOUT = new RegExp('^(?:(?:Silkscreen|Courtyard|FabricationNote|' +
  'PcbNote)\\w+|Schematic(?!Symbol$)\\w+|Pcb(?:Trace|Via|SoldermaskOpening)|' +
  'Footprint|Symbol|SmtPad|PlatedHole|Hole|Cutout|Keepout|SolderPaste|' +
  'Copper(?:Pour|Text)|Cad(?:Model|Assembly)|Fiducial|NetLabel|TraceHint|' +
  '(?:Autoplaced)?BreakoutPoint|AutoroutingPhase|Constraint|' +
  'DifferentialPair)$');
const RECORDS = { Port: 'source_port', Net: 'source_net',
  Trace: 'source_trace', Via: 'source_manually_placed_via' };
// Properties of a port that only draw or place it.
const DRAWN = /^(?:(?:sch|pcb)[A-Z]\w*|direction|layers?|hasInversionCircle)$/;
const MAX_NAMES = 10;

export const nameOf = component => component.props?.name ??
  component.lowercaseComponentName ??
  (component.__text === undefined ? 'a block' : `text "${component.__text}"`);

/** The component and each component in it. */
export const tree = component =>
  [component, ...(component.children ?? []).flatMap(tree)];

function list(components) {
  const names = components.slice(0, MAX_NAMES).map(nameOf).join(', ');
  const more = components.length - MAX_NAMES;
  return more > 0 ? `${names} and ${more} more` : names;
}

/** tscircuit takes only the first top-level element of each React tree. */
export function findCut({ containers, made }) {
  for (const { children } of containers) {
    if (children.length < 2) continue;
    const cut = children.slice(1).flatMap(tree)
      .filter(item => made.has(item) || item.__text !== undefined);
    return `${children.length} elements have no common parent. tscircuit ` +
      `keeps only ${nameOf(children[0])} and loses ` +
      `${list(cut)}. Put them in one element, for example ` +
      '<board> or <footprint>. A fragment does not join them.';
  }
  return undefined;
}

/**
 * tscircuit skips a port for a pin that its part already has. This is harmless
 * only if the pin that stays belongs to the same part and has each name.
 */
function isRepeatedPort(port, parent) {
  const { name, pinNumber, aliases = [], ...more } = port.props ?? {};
  if (port.componentName !== 'Port' || !parent ||
      Object.keys(more).some(key => !DRAWN.test(key))) return false;
  const names = [name, ...aliases, ...(pinNumber === undefined ? []
    : [`pin${pinNumber}`])].filter(item => item !== undefined);
  return tree(parent).some(other => other.componentName === 'Port' &&
    other.getParentNormalComponent() === parent &&
    names.every(item => other.getNameAndAliases().includes(item)));
}

/** made: each component that React made, with the parent that it was for. */
export function findLost(circuit, made) {
  const attached = new Set(tree(circuit));
  const lost = [...made].filter(([component, parent]) =>
    !attached.has(component) && !isRepeatedPort(component, parent))
    .map(([component]) => component);
  return lost.length === 0 ? undefined
    : `tscircuit did not take ${list(lost)} into the design.`;
}

function elementsIn(value, isElement, seen = new Set()) {
  if (isElement(value)) return [value];
  if (typeof value !== 'object' || value === null || seen.has(value)) return [];
  const kind = Object.getPrototypeOf(value);
  if (!Array.isArray(value) && kind !== Object.prototype && kind !== null) {
    return [];
  }
  seen.add(value);
  return Object.values(value)
    .flatMap(item => elementsIn(item, isElement, seen));
}

/** An element in a property, for example a footprint, that was not used. */
export function findUnused(circuit, rendered, isElement) {
  for (const component of tree(circuit)) {
    // React itself renders the children.
    const { children, ...props } = component.props ?? {};
    for (const [name, value] of Object.entries(props)) {
      if (elementsIn(value, isElement).every(item => rendered.has(item))) {
        continue;
      }
      return `${nameOf(component)} has an element in ${name} that tscircuit ` +
        'does not use.';
    }
  }
  return undefined;
}

/** A component of the design without its record in the output. */
export function findUnexported(circuit, records) {
  const written = new Set(records.map(row =>
    `${row.type} ${row[`${row.type}_id`]}`));
  const missing = tree(circuit).slice(1).filter(component => {
    if (LAYOUT.test(component.componentName)) return false;
    const type = RECORDS[component.componentName] ??
      (component.isGroup ? 'source_group' : 'source_component');
    return !written.has(`${type} ${component[`${type}_id`]}`);
  });
  return missing.length === 0 ? undefined
    : `The output of tscircuit has no record for ${list(missing)}.`;
}
