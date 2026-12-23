// tscircuit accepts some connection properties and makes no trace for them.
// Find each one, so that a pin never stays open without a refusal.

// Each property in @tscircuit/props 0.0.755 that names a pin or a net to join.
const CONNECTIONS = ['connections', 'connectsTo', 'connection', 'pullupFor',
  'pullupTo', 'pulldownFor', 'pulldownTo', 'decouplingFor', 'decouplingTo',
  'bypassFor', 'bypassTo', 'externallyConnectedPins'];
const INTERNAL = ['internallyConnectedPins', 'bridgedPins', 'bridged'];
// These select nets for copper or routing and join no pin, or have an error.
const OTHER = new Set(['CopperPour', 'DifferentialPair', 'Bus',
  'AutoroutingPhase', 'AutoplacedBreakoutPoint', 'Via', 'ErrorPlaceholder']);
const TEXT = new Set(['name', 'displayName', 'text']);

/** The ends that a value names: a text, a list, or an object of pins. */
function ends(value) {
  if (value === undefined || value === null || value === false) return [];
  if (Array.isArray(value)) return value.flatMap(ends);
  // tscircuit also accepts text objects, which its "sel" helper makes.
  return typeof value === 'object' && !(value instanceof String)
    ? Object.values(value).flatMap(ends) : [String(value)];
}

const isNet = value => typeof value === 'string' && value.startsWith('net.');

function givenEnds(component) {
  const isTrace = component.componentName === 'Trace';
  const own = isTrace ? new Set(['from', 'to', 'path']) : TEXT;
  return Object.entries(component.props ?? {}).filter(([name, value]) =>
    !own.has(name) && (CONNECTIONS.includes(name) || isNet(value) ||
      (isTrace && ['start', 'end'].includes(name))))
    .flatMap(([name, value]) => ends(value).map(end => [name, end]));
}

function madeEnds(component) {
  return (component.children ?? [])
    .filter(child => child.componentName === 'Trace')
    .flatMap(({ props }) => ends([props.from, props.to, props.path]));
}

/** A breakout point is a layout hint for a pin that has a net. */
function openBreakout({ props, matchedPort }) {
  return matchedPort && matchedPort._getDirectlyConnectedTraces().length === 0
    ? `has connection "${props.connection}" to a pin without a net` : undefined;
}

/** For findState in run.mjs: a connection that became no trace. */
export function findUnconnected(component) {
  if (OTHER.has(component.componentName)) return undefined;
  if (component.componentName === 'BreakoutPoint') return openBreakout(component);
  const made = madeEnds(component);
  for (const [name, end] of givenEnds(component)) {
    const position = made.indexOf(end);
    // Two properties with one end need two traces.
    if (position === -1) return `has ${name} "${end}" without a connection`;
    made.splice(position, 1);
  }
  const joined = component._getInternallyConnectedPins?.() ?? [];
  const lost = INTERNAL.find(name =>
    ends(component.props?.[name]).length > 0 && joined.length === 0);
  return lost && `has ${lost}, which has no effect`;
}
