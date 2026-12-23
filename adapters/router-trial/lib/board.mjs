// Make a KiCad board of a routing job with the tracks of a router, so that KiCad
// can check its rules. Lengths are in micrometres, with y up as in the design file.
import { parseTree } from "./dsn.mjs";
import { boxOf } from "./shapes.mjs";

const mm = (um) => String(Number((um / 1000).toFixed(6)));
const at = ({ x, y }) => `${mm(x)} ${mm(-y)}`;
const corners = (points) => points.map((point) => `(xy ${at(point)})`).join(" ");

// The tracks and vias of a session. "locked" is the copper that the board had.
export function readSession(text) {
  const routes = parseTree(text).find((item) => item[0] === "routes");
  const network = routes.find((item) => item[0] === "network_out");
  const wires = [];
  const vias = [];
  for (const [, net, ...items] of network.slice(1)) {
    for (const [kind, ...rest] of items) {
      const locked = rest.some((item) => item[0] === "type" && item[1] === "protect");
      if (kind === "wire") {
        const [, layer, width, ...numbers] = rest.find((item) => item[0] === "path");
        const points = [];
        for (let i = 0; i < numbers.length; i += 2) {
          points.push({ x: numbers[i] / 10, y: numbers[i + 1] / 10 });
        }
        wires.push({ net, layer, width: width / 10, points, locked });
      } else {
        vias.push({ net, stack: rest[0], x: rest[1] / 10, y: rest[2] / 10, locked });
      }
    }
  }
  return { wires, vias };
}

export function kicadLayer(design, name) {
  const index = design.layers.indexOf(name);
  if (index === 0) return "F.Cu";
  return index === design.layers.length - 1 ? "B.Cu" : `In${index}.Cu`;
}

function copperOf(design, { wires, vias }) {
  const lines = [];
  for (const wire of wires) {
    wire.points.slice(1).forEach((to, i) => lines.push(`(segment (start ${at(wire.points[i])}) `
      + `(end ${at(to)}) (width ${mm(wire.width)}) (layer "${kicadLayer(design, wire.layer)}") `
      + `(net "${wire.net}"))`));
  }
  for (const via of vias) {
    const [{ size }] = design.stacks.get(via.stack);
    lines.push(`(via (at ${at(via)}) (size ${mm(size)}) (drill ${mm(size / 2)}) `
      + `(layers "F.Cu" "B.Cu") (net "${via.net}"))`);
  }
  return lines;
}

function padLine(design, pad, number) {
  const [shape] = pad.shapes;
  const net = pad.net === null ? "" : ` (net "${pad.net}")`;
  const box = shape.kind === "circle" ? { width: shape.size, height: shape.size }
    : (({ minX, maxX, minY, maxY }) => ({ width: maxX - minX, height: maxY - minY }))(boxOf(shape.points));
  const size = `(at ${at(pad)}) (size ${mm(box.width)} ${mm(box.height)})`;
  const form = shape.kind === "circle" ? "circle" : "rect";
  return pad.shapes.length === design.layers.length
    ? `(pad "${number}" thru_hole ${form} ${size} (drill ${mm(Math.min(box.width, box.height) * 0.6)})`
      + ` (layers "*.Cu")${net})`
    : `(pad "${number}" smd ${form} ${size} (layers "${kicadLayer(design, shape.layer)}")${net})`;
}

// A board from the design file only. It is for the generated boards: each of their
// pads is a rectangle that is not rotated.
export function generatedBoard(design, session) {
  const inner = design.layers.slice(1, -1).map((_, i) => `(${4 + 2 * i} "In${i + 1}.Cu" signal)`);
  const lines = ["(kicad_pcb (version 20260206) (generator \"pcbnew\") (generator_version \"10.0\")",
    "(general (thickness 1.6) (legacy_teardrops no)) (paper \"A3\")",
    `(layers (0 "F.Cu" signal) ${inner.join(" ")} (2 "B.Cu" signal) (25 "Edge.Cuts" user))`];
  const parts = Map.groupBy(design.pads.values(), (pad) => pad.id.split("-")[0]);
  for (const [name, pads] of parts) {
    lines.push(`(footprint "trial:${name}" (layer "F.Cu") (at 0 0)`,
      ...pads.map((pad, i) => padLine(design, pad, i + 1)), ")");
  }
  for (const ring of design.boundary) {
    lines.push(`(gr_poly (pts ${corners(ring)}) (stroke (width 0.05) (type solid)) (fill no) (layer "Edge.Cuts"))`);
  }
  for (const { net, shape } of design.planes) {
    lines.push(`(zone (net "${net}") (layer "${kicadLayer(design, shape.layer)}") (hatch edge 0.5)`
      + " (connect_pads yes (clearance 0.2)) (min_thickness 0.2) (fill yes)"
      + ` (polygon (pts ${corners(shape.points)})))`);
  }
  return [...lines, ...copperOf(design, session), ")", ""].join("\n");
}

export function generatedProject(design) {
  const classes = design.classes.filter((item) => item.nets.some((net) => design.nets.has(net)));
  const entry = (item, name, priority) => ({ name, priority, clearance: item.clearance / 1000,
    track_width: item.width / 1000, via_diameter: 0.6, via_drill: 0.3 });
  return JSON.stringify({
    board: { design_settings: { rules: {
      min_clearance: 0, min_track_width: 0.1, min_via_diameter: 0.3, min_via_annular_width: 0.05,
      min_through_hole_diameter: 0.2,
      min_copper_edge_clearance: design.edgeClearance / 1000,
      min_hole_clearance: design.holeClearance / 1000,
      min_hole_to_hole: design.holeToHole / 1000,
    } } },
    meta: { filename: "board.kicad_pro", version: 3 },
    net_settings: {
      classes: [entry(classes[0], "Default", 2147483647),
        ...classes.map((item, i) => entry(item, item.name, i))],
      meta: { version: 5 },
      netclass_patterns: classes.flatMap((item) => item.nets.map((pattern) =>
        ({ netclass: item.name, pattern }))),
    },
  }, null, 1);
}
