// Convert a routing job to SimpleRouteJson, the input of the tscircuit autorouter.
//
// SimpleRouteJson has one clearance, one via size and rectangles. So the job is
// converted to limits that are never weaker than those that Freerouting gets.
import { boxOf, coverPolygon, inside, shapeHas, smallestRectangle }
  from "./shapes.mjs";
import { TrialError } from "./dsn.mjs";

const mm = (um) => Number((um / 1000).toFixed(6));

// The router sees only the layers for tracks. Each via goes through the board, so
// a layer without routing changes nothing for it. Its own copper goes to all layers.
export function visibleLayers(design) {
  const names = new Set(design.classes.filter((item) => item.routed)
    .flatMap((item) => item.layers));
  return design.layers.filter((name) => names.has(name));
}

export function routerLayer(index, count) {
  if (index === 0) return "top";
  return index === count - 1 ? "bottom" : `inner${index}`;
}

// The router treats the width of a net as a wish: it uses the smallest width of the
// board where there is no space. "wide" gives all tracks the largest width instead.
function limitsOf(design, wide) {
  const routed = design.classes.filter((item) => item.routed && item.nets.length > 0);
  if (routed.length === 0) throw new TrialError("no_nets", "No net is for the router.");
  const sizes = routed.map((item) => viaSize(design, item)).filter((size) => size > 0);
  return {
    clearance: Math.max(...routed.map((item) => item.clearance)),
    width: (wide ? Math.max : Math.min)(...routed.map((item) => item.width)),
    via: sizes.length > 0 ? Math.max(...sizes) : Math.max(...routed.map((item) => item.width)),
  };
}

function viaSize(design, item) {
  const shapes = item.via === null ? [] : design.stacks.get(item.via);
  return Math.max(0, ...shapes.map((shape) => shape.size));
}

// The groups of pads of one net that a zone connects already. The check of
// Copperline counts them in the same way: the position is in the zone outline.
function zoneGroups(design, net) {
  const planes = design.planes.filter((plane) => plane.net === net.name);
  const groups = new Map();
  for (const pin of net.pins) {
    const pad = design.pads.get(pin);
    const index = planes.findIndex((plane) => pad.shapes.some((s) => s.layer === plane.shape.layer)
      && inside(pad, plane.shape.points));
    const key = index < 0 ? pin : `zone ${index}`;
    groups.set(key, [...(groups.get(key) ?? []), pad]);
  }
  return [...groups.values()];
}

// The router has no zones. For a net with a zone, give it only the shortest
// connections between the groups. All other nets go to it complete.
function shortestLinks(groups) {
  const joined = [groups[0]];
  const rest = groups.slice(1);
  const links = [];
  while (rest.length > 0) {
    let best = { length: Infinity };
    rest.forEach((group, index) => {
      for (const to of group) {
        for (const from of joined.flat()) {
          const length = Math.hypot(to.x - from.x, to.y - from.y);
          if (length < best.length) best = { length, index, pads: [from, to] };
        }
      }
    });
    links.push(best.pads);
    joined.push(...rest.splice(best.index, 1));
  }
  return links;
}

class Builder {
  constructor(design, wide) {
    this.design = design;
    this.layers = visibleLayers(design);
    this.limits = limitsOf(design, wide);
    this.names = this.layers.map((_, i) => routerLayer(i, this.layers.length));
    this.obstacles = [];
    this.notes = new Set();
  }

  // Copper on a layer that the router does not see still stops its vias.
  namesOf(layer) {
    const index = this.layers.indexOf(layer);
    if (layer !== null && index >= 0) return [this.names[index]];
    if (layer !== null) this.notes.add("copper_on_hidden_layer");
    return this.names;
  }

  add(rectangle, layers, net, grow, more = {}) {
    this.obstacles.push({
      obstacleId: `o${this.obstacles.length}`,
      type: "rect",
      layers,
      center: { x: mm(rectangle.x), y: mm(rectangle.y) },
      width: mm(rectangle.width + 2 * grow),
      height: mm(rectangle.height + 2 * grow),
      ...(rectangle.degrees ? { ccwRotationDegrees: rectangle.degrees } : {}),
      connectedTo: net === null ? [] : [net],
      ...more,
    });
  }

  // The part of a clearance that is larger than the clearance of all obstacles.
  extra(clearance) {
    return Math.max(0, clearance - this.limits.clearance);
  }

  clearanceOf(net) {
    const item = net === null ? null : this.design.nets.get(net);
    return (item?.class ?? this.design.classes.at(-1)).clearance;
  }

  addPads() {
    for (const pad of this.design.pads.values()) {
      const grow = this.extra(Math.max(pad.clearance, this.clearanceOf(pad.net)));
      const seen = new Map();
      for (const shape of pad.shapes) {
        const rectangle = shape.kind === "circle"
          ? { ...shape.center, width: shape.size, height: shape.size, degrees: 0 }
          : smallestRectangle(shape.points);
        const key = JSON.stringify(rectangle);
        const known = seen.get(key) ?? { rectangle, round: shape.kind === "circle", layers: [] };
        // A pad on a hidden layer only, such as a hole, is on all layers.
        if (this.layers.includes(shape.layer)) known.layers.push(...this.namesOf(shape.layer));
        seen.set(key, known);
      }
      for (const { rectangle, round, layers } of seen.values()) {
        if (layers.length > 0) {
          this.add(rectangle, layers, pad.net, grow, round ? { shape: "circle" } : {});
        }
      }
    }
  }

  addAreas() {
    for (const area of this.design.areas) {
      if (!area.hole && !(area.tracks && area.vias)) this.notes.add("area_closed_for_both");
      const grow = this.extra(area.hole ? this.design.edgeClearance : area.clearance);
      const { shape } = area;
      const rectangles = shape.kind === "circle"
        ? [{ ...shape.center, width: shape.size, height: shape.size, degrees: 0 }]
        : coverPolygon(shape.points, 100);
      for (const rectangle of rectangles) this.add(rectangle, this.namesOf(shape.layer), null, grow);
    }
  }

  lockedTraces() {
    const traces = [];
    const add = (net, route) => traces.push({ type: "pcb_trace", isFixed: true,
      pcb_trace_id: `locked${traces.length}`, connection_name: net, connectsTo: [net], route });
    for (const wire of this.design.wires.filter((item) => item.locked)) {
      const [layer] = this.namesOf(wire.layer);
      const width = mm(wire.width + 2 * this.extra(this.clearanceOf(wire.net)));
      if (!this.layers.includes(wire.layer)) continue;
      add(wire.net, wire.points.map((p) => ({ route_type: "wire", x: mm(p.x), y: mm(p.y),
        width, layer })));
    }
    for (const via of this.design.vias.filter((item) => item.locked)) {
      const size = Math.max(...this.design.stacks.get(via.stack).map((shape) => shape.size));
      const [from, to] = [this.names[0], this.names.at(-1)];
      const at = { x: mm(via.x), y: mm(via.y) };
      const width = this.limits.width;
      add(via.net, [
        { route_type: "wire", ...at, width: mm(width), layer: from },
        { route_type: "via", ...at, from_layer: from, to_layer: to, layers: this.names,
          via_diameter: mm(size + 2 * this.extra(this.clearanceOf(via.net))) },
        { route_type: "wire", ...at, width: mm(width), layer: to },
      ]);
    }
    return traces;
  }

  // The router ends a track in a pad also where an area without tracks covers the
  // pad. So it gets only the layers of the pad that are open.
  covered(pad, layer) {
    return this.design.areas.some((area) => area.tracks && !area.hole
      && (area.shape.layer === null || area.shape.layer === layer) && shapeHas(area.shape, pad));
  }

  point(pad) {
    const all = pad.shapes.filter((shape) => shapeHas(shape, pad, 1))
      .map((shape) => shape.layer).filter((layer) => this.layers.includes(layer));
    const open = all.filter((layer) => !this.covered(pad, layer));
    const layers = (open.length > 0 ? open : all)
      .map((layer) => this.names[this.layers.indexOf(layer)]);
    if (layers.length === 0) return null;
    return { x: mm(pad.x), y: mm(pad.y), pointId: pad.id, pcb_port_id: pad.id,
      ...(layers.length === 1 ? { layer: layers[0] } : { layers: [...new Set(layers)] }) };
  }

  connections() {
    const connections = [];
    const add = (net, name, pads) => {
      const points = pads.map((pad) => this.point(pad)).filter((point) => point !== null);
      if (points.length < pads.length) this.notes.add("pad_without_routing_layer");
      if (points.length > 1) {
        connections.push({ name, source_trace_id: net.name, netConnectionName: net.name,
          nominalTraceWidth: mm(Math.max(net.class.width, this.limits.width)), pointsToConnect: points });
      }
    };
    for (const net of this.design.nets.values()) {
      if (!net.class.routed || net.pins.length < 2) continue;
      const groups = zoneGroups(this.design, net);
      if (groups.length === net.pins.length) {
        add(net, net.name, groups.flat());
      } else if (groups.length > 1) {
        shortestLinks(groups).forEach((pads, i) => add(net, `${net.name}_link${i}`, pads));
      }
    }
    return connections;
  }

  board() {
    if (this.design.boundary.length !== 1) {
      throw new TrialError("unsupported_board", "The router needs exactly one board outline.");
    }
    const [ring] = this.design.boundary;
    const box = boxOf(ring);
    return {
      bounds: { minX: mm(box.minX), maxX: mm(box.maxX), minY: mm(box.minY), maxY: mm(box.maxY) },
      outline: ring.map((p) => ({ x: mm(p.x), y: mm(p.y) })),
    };
  }

  build() {
    const { clearance, width, via } = this.limits;
    this.addPads();
    this.addAreas();
    const traces = this.lockedTraces();
    return {
      layerCount: this.layers.length,
      minTraceWidth: mm(width),
      nominalTraceWidth: mm(width),
      minViaDiameter: mm(via),
      minViaPadDiameter: mm(via),
      minViaHoleDiameter: mm(via / 2),
      defaultObstacleMargin: mm(clearance),
      minTraceToPadEdgeClearance: mm(clearance),
      minViaEdgeToPadEdgeClearance: mm(clearance),
      minPadEdgeToPadEdgeClearance: mm(clearance),
      minBoardEdgeClearance: mm(this.design.edgeClearance),
      minTraceToHoleEdgeClearance: mm(Math.max(this.design.holeClearance, clearance)),
      minViaHoleEdgeToViaHoleEdgeClearance: mm(this.design.holeToHole),
      allowBlindAndBuriedVias: false,
      allowJumpers: false,
      allowViaInPad: false,
      ...this.board(),
      obstacles: this.obstacles,
      connections: this.connections(),
      ...(traces.length > 0 ? { traces } : {}),
    };
  }
}

export function toRouteJson(design, wide = false) {
  const builder = new Builder(design, wide);
  return { problem: builder.build(), layers: builder.layers, notes: [...builder.notes].sort() };
}

