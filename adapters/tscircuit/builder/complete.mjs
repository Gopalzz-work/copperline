// tscircuit can lose a part of a design without a message. Prove the opposite:
// everything that React made is in the design, and everything in the design
// that the engine reads has a record in the output.
import { readFileSync } from 'node:fs';

// The decision for each kind of component of the pinned packages. A test
// compares the table with the packages. A kind that is not here is refused.
const KINDS = new Map(JSON.parse(readFileSync(
  new URL('./kinds.json', import.meta.url), 'utf8')).flatMap(({ kinds,
  ...group }) => kinds.map(kind => [kind, group])));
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

export function elementsIn(value, isElement, seen = new Set()) {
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

/** A component without a supported kind, or without its record. */
export function findUnexported(circuit, records) {
  const written = new Set(records.map(row =>
    `${row.type} ${row[`${row.type}_id`]}`));
  const all = tree(circuit).slice(1);
  const refused = all.find(({ componentName }) =>
    (KINDS.get(componentName)?.decision ?? 'refused') === 'refused');
  if (refused) {
    return `${nameOf(refused)} is a ${refused.componentName}, which is not ` +
      'in the supported subset.';
  }
  const missing = all.filter(component => {
    const { record } = KINDS.get(component.componentName);
    return record && !written.has(`${record} ${component[`${record}_id`]}`);
  });
  return missing.length === 0 ? undefined
    : `The output of tscircuit has no record for ${list(missing)}.`;
}

/**
 * tscircuit stops with a TypeError if an element in a property gives nothing.
 * empty: the elements that React rendered without a result.
 */
export function findEmpty(circuit, empty, isElement) {
  for (const component of tree(circuit)) {
    const { children, ...props } = component.props ?? {};
    const found = Object.entries(props).find(([, value]) =>
      elementsIn(value, isElement).some(item => empty.has(item)));
    if (found) {
      return `${nameOf(component)} has an element in ${found[0]} that gives ` +
        'nothing. Give one element, for example <footprint>, or remove ' +
        'the property.';
    }
  }
  return undefined;
}
