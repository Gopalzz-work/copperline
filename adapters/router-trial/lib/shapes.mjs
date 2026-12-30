// Geometry for the comparison. Lengths are in micrometres.

export function boxOf(points) {
  const xs = points.map((p) => p.x);
  const ys = points.map((p) => p.y);
  return { minX: Math.min(...xs), maxX: Math.max(...xs),
    minY: Math.min(...ys), maxY: Math.max(...ys) };
}

export function inside(point, ring) {
  let odd = false;
  for (let i = 0, j = ring.length - 1; i < ring.length; j = i, i += 1) {
    const [a, b] = [ring[i], ring[j]];
    if ((a.y > point.y) !== (b.y > point.y)
      && point.x < ((b.x - a.x) * (point.y - a.y)) / (b.y - a.y) + a.x) odd = !odd;
  }
  return odd;
}

function hull(points) {
  const sorted = [...points].sort((a, b) => a.x - b.x || a.y - b.y);
  const turn = (o, a, b) => (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
  const half = (list) => {
    const out = [];
    for (const p of list) {
      while (out.length > 1 && turn(out.at(-2), out.at(-1), p) <= 0) out.pop();
      out.push(p);
    }
    return out.slice(0, -1);
  };
  return [...half(sorted), ...half(sorted.reverse())];
}

// The smallest rectangle in any direction around the points. angle is counter-clockwise.
export function smallestRectangle(points) {
  const corners = hull(points);
  let best = null;
  for (let i = 0; i < corners.length; i += 1) {
    const [a, b] = [corners[i], corners[(i + 1) % corners.length]];
    const angle = Math.atan2(b.y - a.y, b.x - a.x) % (Math.PI / 2);
    const [cos, sin] = [Math.cos(angle), Math.sin(angle)];
    const box = boxOf(corners.map((p) => ({ x: p.x * cos + p.y * sin, y: p.y * cos - p.x * sin })));
    const [width, height] = [box.maxX - box.minX, box.maxY - box.minY];
    // A small preference for a rectangle that is not rotated, for equal areas.
    const cost = width * height * (Math.abs(angle) < 1e-9 ? 1 : 1.000001);
    if (best === null || cost < best.cost) {
      const [u, v] = [(box.minX + box.maxX) / 2, (box.minY + box.maxY) / 2];
      best = { cost, x: u * cos - v * sin, y: u * sin + v * cos, width, height,
        degrees: (angle * 180) / Math.PI };
    }
  }
  return best;
}

export function areaOf(ring) {
  let sum = 0;
  for (let i = 0; i < ring.length; i += 1) {
    const [a, b] = [ring[i], ring[(i + 1) % ring.length]];
    sum += a.x * b.y - b.x * a.y;
  }
  return Math.abs(sum) / 2;
}

// Rectangles that together cover the polygon. The strips are between the y values
// of its corners, and at most "step" high where an edge is not vertical.
export function coverPolygon(ring, step) {
  const levels = [...new Set(ring.map((p) => p.y))].sort((a, b) => a - b);
  const strips = [];
  for (let i = 0; i + 1 < levels.length; i += 1) {
    const [low, high] = [levels[i], levels[i + 1]];
    const count = slopes(ring, low, high) ? Math.ceil((high - low) / step) : 1;
    for (let k = 0; k < count; k += 1) {
      const from = low + ((high - low) * k) / count;
      const to = low + ((high - low) * (k + 1)) / count;
      for (const [left, right] of spans(ring, from, to)) {
        strips.push({ x: (left + right) / 2, y: (from + to) / 2,
          width: right - left, height: to - from, degrees: 0 });
      }
    }
  }
  return strips;
}

const crosses = (a, b, y) => Math.min(a.y, b.y) < y && Math.max(a.y, b.y) > y;

function slopes(ring, low, high) {
  return ring.some((a, i) => {
    const b = ring[(i + 1) % ring.length];
    return a.x !== b.x && crosses(a, b, (low + high) / 2);
  });
}

function spans(ring, low, high) {
  const middle = (low + high) / 2;
  const at = (a, b, y) => a.x + ((b.x - a.x) * (y - a.y)) / (b.y - a.y);
  const edges = [];
  ring.forEach((a, i) => {
    const b = ring[(i + 1) % ring.length];
    if (crosses(a, b, middle)) edges.push([at(a, b, middle), at(a, b, low), at(a, b, high)]);
  });
  edges.sort((a, b) => a[0] - b[0]);
  const out = [];
  for (let i = 0; i + 1 < edges.length; i += 2) {
    out.push([Math.min(edges[i][1], edges[i][2]), Math.max(edges[i + 1][1], edges[i + 1][2])]);
  }
  return out;
}

export function distanceToSegment(p, a, b) {
  const [dx, dy] = [b.x - a.x, b.y - a.y];
  const length = dx * dx + dy * dy;
  const t = length === 0 ? 0
    : Math.max(0, Math.min(1, ((p.x - a.x) * dx + (p.y - a.y) * dy) / length));
  return Math.hypot(p.x - a.x - t * dx, p.y - a.y - t * dy);
}

// Is the complete disc in the shape?
export function coversDisc(shape, disc) {
  const { center, size } = disc;
  if (shape.kind === "circle") {
    return Math.hypot(center.x - shape.center.x, center.y - shape.center.y) + size / 2 <= shape.size / 2;
  }
  return inside(center, shape.points) && shape.points.every((point, i) =>
    distanceToSegment(center, point, shape.points[(i + 1) % shape.points.length]) >= size / 2);
}

// Is the complete second shape in the first one? A common edge is permitted. In steps of 0.1
// micrometres, a corner on an edge can be 0.05 micrometres away from it.
export function covers(shape, other) {
  if (other.kind === "circle") return coversDisc(shape, other);
  if (shape.kind === "circle") {
    return other.points.every((p) => Math.hypot(p.x - shape.center.x, p.y - shape.center.y) <= shape.size / 2);
  }
  const edges = (points) => points.map((a, i) => [a, points[(i + 1) % points.length]]);
  const onEdge = (p, points) => edges(points).some(([a, b]) => distanceToSegment(p, a, b) <= 0.05);
  const side = (a, b, p) => Math.sign((b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x));
  const cross = ([a, b], [c, d]) => side(a, b, c) * side(a, b, d) < 0 && side(c, d, a) * side(c, d, b) < 0
    && ![[a, c, d], [b, c, d], [c, a, b], [d, a, b]].some(([p, q, r]) => distanceToSegment(p, q, r) <= 0.05);
  return other.points.every((p) => inside(p, shape.points) || onEdge(p, shape.points))
    && !shape.points.some((p) => inside(p, other.points) && !onEdge(p, other.points))
    && !edges(shape.points).some((one) => edges(other.points).some((two) => cross(one, two)));
}

export function shapeHas(shape, point, slack = 0) {
  return shape.kind === "circle"
    ? Math.hypot(point.x - shape.center.x, point.y - shape.center.y) <= shape.size / 2 + slack
    : inside(point, shape.points);
}
