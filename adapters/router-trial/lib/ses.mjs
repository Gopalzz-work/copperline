// Write the result of the tscircuit autorouter as a Specctra session, so that the
// same check of Copperline (cp_ses_check) examines the results of both routers.
import { readSession } from "./board.mjs";
import { TrialError } from "./dsn.mjs";
import { routerLayer } from "./srj.mjs";

const units = (mm) => Math.round(mm * 10000);
const micrometres = (um) => Math.round(um * 10);
const samePlace = (a, b) => a.x === b.x && a.y === b.y && a.layer === b.layer;

function refuse(message) {
  throw new TrialError("router_output", message);
}

function netOf(trace, design) {
  const name = String(trace.connection_name).replace(/_link\d+.*$/, "");
  const net = design.nets.get(name) ?? design.nets.get(name.replace(/_.*$/, ""));
  return net ?? refuse(`The track "${trace.connection_name}" has no net.`);
}

// The tracks and vias of one path of the router. A width belongs to the part of
// the path that starts at its point.
function pieces(trace, layerOf) {
  const wires = [];
  const vias = [];
  let last = null;
  for (const step of trace.route) {
    if (step.route_type === "wire") {
      const point = { x: units(step.x), y: units(step.y), layer: layerOf(step.layer),
        width: units(step.width) };
      if (last !== null && last.layer === point.layer && !samePlace(last, point)) {
        wires.push({ layer: point.layer, width: Math.min(last.width, point.width),
          from: last, to: point });
      }
      last = point;
    } else if (step.route_type === "via") {
      layerOf(step.from_layer);
      layerOf(step.to_layer);
      vias.push({ x: units(step.x), y: units(step.y), size: units(step.via_diameter ?? 0) });
      last = null;
    } else if (step.route_type === "through_obstacle") {
      last = null;
    } else {
      refuse(`The path has an unknown part "${step.route_type}".`);
    }
  }
  return { wires, vias };
}

function lockedOf(design) {
  const wires = design.wires.filter((item) => item.locked).flatMap((wire) =>
    wire.points.slice(1).map((to, i) => ({ net: wire.net, layer: wire.layer,
      width: micrometres(wire.width), locked: true,
      from: { x: micrometres(wire.points[i].x), y: micrometres(wire.points[i].y) },
      to: { x: micrometres(to.x), y: micrometres(to.y) } })));
  const vias = design.vias.filter((item) => item.locked).map((via) => ({ net: via.net,
    stack: via.stack, x: micrometres(via.x), y: micrometres(via.y), locked: true }));
  return { wires, vias };
}

// The router lists a via once for each connection that uses it. On the board it is one via.
function oneViaForEachPlace(vias) {
  const places = new Set();
  return vias.filter((via) => {
    const place = [via.net, via.stack, via.x, via.y].join(" ");
    const first = !places.has(place);
    places.add(place);
    return first;
  });
}

export function sessionItems(design, layers, traces) {
  const names = new Map(layers.map((layer, i) => [routerLayer(i, layers.length), layer]));
  const layerOf = (name) => names.get(name) ?? refuse(`The layer "${name}" is unknown.`);
  const items = lockedOf(design);
  for (const trace of traces) {
    const net = netOf(trace, design);
    const found = pieces(trace, layerOf);
    items.wires.push(...found.wires.map((wire) => ({ ...wire, net: net.name, locked: false })));
    for (const via of found.vias) {
      if (net.class.via === null) refuse("The router used a via, but the board has none.");
      items.vias.push({ ...via, net: net.name, stack: net.class.via, locked: false });
    }
  }
  return { ...items, vias: oneViaForEachPlace(items.vias) };
}

// Write a session of an earlier version of this tool again, with each via one time.
export function rewriteSession(design, text) {
  const { wires, vias } = readSession(text);
  const items = { wires: wires.flatMap(({ points, ...wire }) => points.slice(1).map((to, i) => ({ ...wire,
    width: micrometres(wire.width), from: { x: micrometres(points[i].x), y: micrometres(points[i].y) },
    to: { x: micrometres(to.x), y: micrometres(to.y) } }))),
  vias: oneViaForEachPlace(vias.map((via) => ({ ...via, x: micrometres(via.x), y: micrometres(via.y) }))) };
  return { text: writeSession(design, items), same_vias: vias.length - items.vias.length };
}

export function writeSession(design, items) {
  const out = ["(session copperline", "  (base_design copperline)", "  (placement",
    "    (resolution um 10)"];
  design.components.forEach(({ image, place }) => out.push(`    (component ${image}`,
    `      (place ${place} 0 0 front 0)`, "    )"));
  out.push("  )", "  (was_is", "  )", "  (routes", "    (resolution um 10)", "    (parser",
    "    )", "    (library_out", "    )", "    (network_out");
  const nets = new Map();
  const of = (net) => nets.get(net) ?? nets.set(net, []).get(net);
  const type = (item) => (item.locked ? " (type protect)" : "");
  for (const { net, layer, width, from, to, ...item } of items.wires) {
    of(net).push(`        (wire (path ${layer} ${width} ${from.x} ${from.y} ${to.x} ${to.y})${type(item)})`);
  }
  for (const via of items.vias) of(via.net).push(`        (via ${via.stack} ${via.x} ${via.y}${type(via)})`);
  for (const [net, lines] of nets) out.push(`      (net ${net}`, ...lines, "      )");
  return [...out, "    )", "  )", ")", ""].join("\n");
}
