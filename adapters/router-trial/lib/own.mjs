// Compare the result of the tscircuit autorouter with its own input, without the
// conversion back to the board. An error here comes from the router, not from this
// comparison. It examines new tracks and vias near the obstacles of other nets.
const root = (name) => String(name).replace(/_link\d+.*$/, "").replace(/^(n\d+)_.*$/, "$1");

// The distance from a line to a rectangle in the coordinates of the rectangle.
function lineToBox(a, b, w, h) {
  const inBox = (p) => Math.abs(p.x) <= w && Math.abs(p.y) <= h;
  if (inBox(a) || inBox(b)) return 0;
  const corners = [[-w, -h], [w, -h], [w, h], [-w, h]].map(([x, y]) => ({ x, y }));
  let best = Infinity;
  corners.forEach((c, i) => {
    const d = corners[(i + 1) % 4];
    if (cross(a, b, c, d)) best = 0;
    best = Math.min(best, near(c, a, b), near(a, c, d), near(b, c, d));
  });
  return best;
}

function near(p, a, b) {
  const [dx, dy] = [b.x - a.x, b.y - a.y];
  const size = dx * dx + dy * dy;
  const t = size === 0 ? 0 : Math.max(0, Math.min(1, ((p.x - a.x) * dx + (p.y - a.y) * dy) / size));
  return Math.hypot(p.x - a.x - t * dx, p.y - a.y - t * dy);
}

function cross(a, b, c, d) {
  const side = (p, q, r) => Math.sign((q.x - p.x) * (r.y - p.y) - (q.y - p.y) * (r.x - p.x));
  return side(a, b, c) * side(a, b, d) < 0 && side(c, d, a) * side(c, d, b) < 0;
}

function pieces(trace) {
  const out = [];
  let last = null;
  for (const step of trace.route) {
    if (step.route_type === "via") {
      out.push({ a: step, b: step, half: step.via_diameter / 2, layers: null });
    } else if (step.route_type === "wire") {
      if (last?.layer === step.layer) {
        out.push({ a: last, b: step, half: Math.min(last.width, step.width) / 2, layers: [step.layer] });
      }
      last = step;
    }
    if (step.route_type !== "wire") last = null;
  }
  return out;
}

// "slack" is 0.5 micrometres: a smaller error can come from the rounding.
export function ownErrors(problem, traces, slack = 0.0005) {
  const count = { overlaps: 0, too_near: 0 };
  for (const trace of traces.filter((item) => !item.isFixed)) {
    for (const piece of pieces(trace)) {
      for (const box of problem.obstacles) {
        if (box.connectedTo.includes(root(trace.connection_name))) continue;
        if (piece.layers !== null && !box.layers.includes(piece.layers[0])) continue;
        const angle = -((box.ccwRotationDegrees ?? 0) * Math.PI) / 180;
        const turn = (p) => {
          const [x, y] = [p.x - box.center.x, p.y - box.center.y];
          return { x: x * Math.cos(angle) - y * Math.sin(angle), y: x * Math.sin(angle) + y * Math.cos(angle) };
        };
        const gap = (box.shape === "circle" ? near({ x: 0, y: 0 }, turn(piece.a), turn(piece.b)) - box.width / 2
          : lineToBox(turn(piece.a), turn(piece.b), box.width / 2, box.height / 2)) - piece.half;
        if (gap < -slack) count.overlaps += 1;
        else if (gap < problem.defaultObstacleMargin - slack) count.too_near += 1;
      }
    }
  }
  return count;
}
