// Read the design file that Copperline writes for Freerouting (cp_dsn_write).
// Both routers of the comparison get this file, so both get the same pads,
// limits, areas and locked tracks. Lengths are in micrometres, with y up.

export class TrialError extends Error {
  constructor(reason, message) {
    super(message);
    this.reason = reason;
  }
}

function fail(message) {
  throw new TrialError("invalid_design", message);
}

// A list is an array, and an atom is a string.
export function parseTree(text) {
  const root = [];
  const open = [root];
  const token = /"([^"]*)"(?=[\s()])|[()]|[^\s()]+/g;
  // The parser part defines the quote character: skip it as a word.
  for (const match of text.replace("(string_quote \")", "").matchAll(token)) {
    const [word] = match;
    if (word === "(") {
      const list = [];
      open.at(-1).push(list);
      open.push(list);
    } else if (word === ")") {
      if (open.length === 1) fail("The file has a bracket without its start.");
      open.pop();
    } else {
      open.at(-1).push(match[1] ?? word);
    }
  }
  if (open.length !== 1 || root.length !== 1) fail("The file is not complete.");
  return root[0];
}

const parts = (list, name) => list.filter((item) => Array.isArray(item) && item[0] === name);

function part(list, name) {
  const found = parts(list, name);
  if (found.length !== 1) fail(`The file needs one "${name}", not ${found.length}.`);
  return found[0];
}

function number(word) {
  const value = Number(word);
  if (typeof word !== "string" || word === "" || !Number.isFinite(value)) {
    fail(`"${word}" is not a number.`);
  }
  return value;
}

function pointsOf(words) {
  if (words.length % 2 !== 0) fail("A coordinate is missing.");
  const points = [];
  for (let i = 0; i < words.length; i += 2) {
    points.push({ x: number(words[i]), y: number(words[i + 1]) });
  }
  return points;
}

function ring(words) {
  const points = pointsOf(words);
  const [first, last] = [points[0], points.at(-1)];
  if (points.length > 1 && first.x === last.x && first.y === last.y) points.pop();
  if (points.length < 3) fail("An area has less than three corners.");
  return points;
}

// "layer" is null for an area on each layer.
function shapeOf(list) {
  const [kind, layer, size, ...rest] = list;
  const on = layer === "signal" || layer === "pcb" ? null : layer;
  if (kind === "circle") {
    const [center = { x: 0, y: 0 }] = pointsOf(rest);
    return { kind, layer: on, center, size: number(size) };
  }
  if (kind === "polygon" && number(size) === 0) {
    return { kind, layer: on, points: ring(rest) };
  }
  return fail(`The shape "${kind}" is not known.`);
}

// The clearance of a pad or an area of its own. Copperline names the class after
// the distance in steps of 0.1 micrometres. The class "edge" is for the holes.
function ownClearance(items) {
  const name = parts(items, "clearance_class")[0]?.[1];
  if (name === undefined || name === "edge") return 0;
  if (!/^c\d+$/.test(name)) fail(`The clearance class "${name}" is not known.`);
  return Number(name.slice(1)) / 10;
}

function layerType(layer) {
  const [, type] = part(layer, "type");
  if (type !== "signal" && type !== "power") fail(`The layer type "${type}" is not known.`);
  return type;
}

function structureOf(tree) {
  const structure = part(tree, "structure");
  const areas = [];
  for (const kind of ["keepout", "wire_keepout", "via_keepout"]) {
    for (const [, name, shape, ...more] of parts(structure, kind)) {
      areas.push({ name, clearance: ownClearance(more), shape: shapeOf(shape), tracks: kind !== "via_keepout",
        vias: kind !== "wire_keepout", hole: name.startsWith("h") });
    }
  }
  const rules = parts(part(structure, "rule"), "clearance");
  const edge = rules.find((rule) => rule[2]?.[1] === "default_edge");
  return {
    layers: parts(structure, "layer").map((layer) => layer[1]),
    // The layers for new tracks. "use_layer" of a class also has the layers with a zone.
    signals: parts(structure, "layer").filter((layer) => layerType(layer) === "signal").map((layer) => layer[1]),
    boundary: parts(structure, "boundary").map((item) => ring(item[1].slice(3))),
    areas,
    planes: parts(structure, "plane").map(([, net, shape]) => ({ net, shape: shapeOf(shape) })),
    edgeClearance: edge ? number(edge[1]) : 0,
  };
}

function libraryOf(tree) {
  const library = part(tree, "library");
  const stacks = new Map();
  for (const [, name, ...items] of parts(library, "padstack")) {
    stacks.set(name, parts(items, "shape").map(([, shape]) => shapeOf(shape)));
  }
  const images = new Map();
  for (const [, name, ...items] of parts(library, "image")) {
    images.set(name, parts(items, "pin").map(([, stack, id, x, y]) =>
      ({ stack, id, x: number(x), y: number(y) })));
  }
  return { stacks, images };
}

function padsOf(tree, library) {
  const pads = new Map();
  for (const [, image, place] of parts(part(tree, "placement"), "component")) {
    if (place.slice(2, 6).join(" ") !== "0 0 front 0") fail("A footprint is not at its place.");
    const own = new Map(parts(place, "pin").map(([, id, ...items]) => [id, ownClearance(items)]));
    for (const pin of library.images.get(image) ?? fail("A footprint has no pads.")) {
      const shapes = library.stacks.get(pin.stack) ?? fail("A pad has no shape.");
      pads.set(`${place[1]}-${pin.id}`, { id: `${place[1]}-${pin.id}`, x: pin.x, y: pin.y,
        shapes: shapes.map((shape) => moved(shape, pin)), net: null,
        clearance: own.get(pin.id) ?? 0 });
    }
  }
  return pads;
}

function moved(shape, by) {
  const shift = ({ x, y }) => ({ x: x + by.x, y: y + by.y });
  return shape.kind === "circle" ? { ...shape, center: shift(shape.center) }
    : { ...shape, points: shape.points.map(shift) };
}

function classesOf(network, closed) {
  return parts(network, "class").map(([, name, ...items]) => {
    const circuit = part(items, "circuit");
    const rule = part(items, "rule");
    return {
      name,
      nets: items.filter((item) => typeof item === "string"),
      layers: part(circuit, "use_layer").slice(1),
      via: parts(circuit, "use_via")[0]?.[1] ?? null,
      width: number(part(rule, "width")[1]),
      clearance: number(part(rule, "clearance")[1]),
      routed: !closed.has(name),
    };
  });
}

function wiringOf(tree) {
  const wiring = part(tree, "wiring");
  const locked = (item) => parts(item, "type")[0]?.[1] === "protect";
  return {
    wires: parts(wiring, "wire").map((wire) => {
      const [, layer, width, ...rest] = part(wire, "path");
      return { layer, width: number(width), points: pointsOf(rest),
        net: part(wire, "net")[1], locked: locked(wire) };
    }),
    vias: parts(wiring, "via").map((via) => ({ stack: via[1], x: number(via[2]),
      y: number(via[3]), net: part(via, "net")[1], locked: locked(via) })),
  };
}

// settings is the settings file of Freerouting. It has the classes that are not
// for the router and the clearances of holes, which the design file cannot have.
export function readDesign(text, settings) {
  const tree = parseTree(text);
  if (tree[0] !== "pcb") fail("This is not a design file.");
  if (part(tree, "unit")[1] !== "um") fail("The unit is not micrometres.");
  const router = settings.router ?? fail("The settings have no router part.");
  const structure = structureOf(tree);
  const library = libraryOf(tree);
  const pads = padsOf(tree, library);
  const network = part(tree, "network");
  const classes = classesOf(network, new Set(router.autorouter?.ignore_net_classes ?? []));
  const nets = new Map();
  for (const [, name, ...items] of parts(network, "net")) {
    const pins = parts(items, "pins")[0]?.slice(1) ?? [];
    const owner = classes.find((item) => item.nets.includes(name)) ?? fail(`${name} has no class.`);
    for (const pin of pins) {
      (pads.get(pin) ?? fail(`The pad ${pin} does not exist.`)).net = name;
    }
    nets.set(name, { name, pins, class: owner });
  }
  const components = parts(part(tree, "placement"), "component")
    .map(([, image, place]) => ({ image, place: place[1] }));
  return { ...structure, ...wiringOf(tree), components, pads, nets, classes, stacks: library.stacks,
    holeClearance: number(String(router.hole_clearance_um ?? 0)),
    holeToHole: number(String(router.hole_to_hole_um ?? 0)) };
}
