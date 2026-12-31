// tscircuit ignores a statement about a pin that a part does not have. Find
// each one, so that no pin, label or rule gets lost.

/** The names of each pin of a part, or undefined for another component. */
function pinNames(component) {
  if (!component.source_component_id || component.componentName === 'Port') {
    return undefined;
  }
  return (component._getAllPortsFromChildren?.() ?? [])
    .filter(port => port.getParentNormalComponent() === component)
    .map(port => port.getNameAndAliases().map(String));
}

/** [pin, labels] for each entry of pinLabels, which can also be a list. */
const labelsOf = ({ pinLabels = {} }) => Object.entries(pinLabels ?? {})
  .map(([key, value]) => [Array.isArray(pinLabels) ? `pin${Number(key) + 1}`
    : key, [value].flat()]);

/** A rule or a label for a pin that does not exist. */
export function findUnknownPin(component) {
  const pins = pinNames(component);
  if (!pins) return undefined;
  const known = new Set(pins.flat());
  const { noConnect, pinAttributes } = component.props;
  const [name, pin] = [
    ...[noConnect ?? []].flat().map(item => ['noConnect', item]),
    ...Object.keys(pinAttributes ?? {}).map(item => ['pinAttributes', item]),
    ...labelsOf(component.props).map(([item]) => ['pinLabels', item]),
  ].find(([, item]) => !known.has(String(item))) ?? [];
  if (name) return `has ${name} for ${pin}, but it has no such pin`;
  // Only some kinds of parts read noConnect.
  return noConnect && !component._parsedProps.noConnect
    ? 'has noConnect, which has no effect on this kind of part. Use ' +
      'pinAttributes with doNotConnect' : undefined;
}

/** True if a part ignores a label. tscircuit itself reports a wrong form. */
export function losesLabel(component) {
  const pins = pinNames(component);
  return pins !== undefined && labelsOf(component.props).some(([pin, labels]) =>
    labels.some(label => /^\w+$/.test(label) &&
      !pins.some(names => names.includes(pin) && names.includes(label))));
}
