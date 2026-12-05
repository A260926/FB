// Geometry helpers for the SVG editor.
//
// Two segments are "coincident" when they join the same unordered pair of
// checkpoints.  Coincident segments are distinct training resources (different
// IDs), so they must remain separate visual objects: each gets its own
// curvature offset in the drawing.  Route identity never merges them.

export const TEAM_COLORS = [
  '#1d6f42', '#b45309', '#1d4ed8', '#a21caf',
  '#0e7490', '#b91c1c', '#4d7c0f', '#7c2d12',
];

export function teamColor(team) {
  return TEAM_COLORS[(team - 1) % TEAM_COLORS.length];
}

const COINCIDENT_SPACING = 26;

function offsetSequence(n) {
  const out = [];
  for (let i = 0; i < n; i++) {
    if (i === 0) out.push(0);
    else if (i % 2 === 1) out.push(Math.ceil(i / 2));
    else out.push(-i / 2);
  }
  return out;
}

function checkpointMap(course) {
  const map = new Map();
  for (const cp of course.checkpoints || []) map.set(cp.id, cp);
  return map;
}

export function dist(a, b) {
  return Math.hypot(b.x - a.x, b.y - a.y);
}

// buildEdgeGeometry returns Map(edgeId -> geometry).  Geometry fields:
//   p0/p1 (the segment's own from/to endpoints), ctrl (quadratic control),
//   path (SVG path for the edge as declared), pointAt(t), tangentAt(t),
//   offset, labelAt, normal.
export function buildEdgeGeometry(course) {
  const cps = checkpointMap(course);
  const groups = new Map();
  (course.edges || []).forEach((edge, index) => {
    const key = [edge.from, edge.to].slice().sort().join('\u0000');
    if (!groups.has(key)) groups.set(key, []);
    groups.get(key).push(index);
  });

  const geoms = new Map();
  for (const indexes of groups.values()) {
    indexes.sort((a, b) => a - b);
    const offsets = offsetSequence(indexes.length);
    indexes.forEach((edgeIndex, k) => {
      const edge = course.edges[edgeIndex];
      const p0 = cps.get(edge.from);
      const p1 = cps.get(edge.to);
      if (!p0 || !p1) return;
      let dx = p1.x - p0.x;
      let dy = p1.y - p0.y;
      const len = Math.hypot(dx, dy) || 1;
      const normal = { x: -dy / len, y: dx / len };
      const offset = offsets[k] * COINCIDENT_SPACING;
      const mid = { x: (p0.x + p1.x) / 2, y: (p0.y + p1.y) / 2 };
      // For a quadratic curve the midpoint displacement is half the control
      // displacement, so double the offset at the control point.
      const ctrl = {
        x: mid.x + normal.x * offset * 2,
        y: mid.y + normal.y * offset * 2,
      };

      const pointAt = (t) => ({
        x: (1 - t) * (1 - t) * p0.x + 2 * (1 - t) * t * ctrl.x + t * t * p1.x,
        y: (1 - t) * (1 - t) * p0.y + 2 * (1 - t) * t * ctrl.y + t * t * p1.y,
      });
      const tangentAt = (t) => {
        const x = 2 * (1 - t) * (ctrl.x - p0.x) + 2 * t * (p1.x - ctrl.x);
        const y = 2 * (1 - t) * (ctrl.y - p0.y) + 2 * t * (p1.y - ctrl.y);
        const l = Math.hypot(x, y) || 1;
        return { x: x / l, y: y / l };
      };
      const labelAt = pointAt(0.5);
      geoms.set(edge.id, {
        edge,
        edgeIndex,
        p0,
        p1,
        ctrl,
        offset,
        normal,
        path: `M ${p0.x} ${p0.y} Q ${ctrl.x} ${ctrl.y} ${p1.x} ${p1.y}`,
        pointAt,
        tangentAt,
        labelAt: { x: labelAt.x + normal.x * 14, y: labelAt.y + normal.y * 14 },
      });
    });
  }
  return geoms;
}

// routePath builds one SVG path for an ordered list of route steps.  Reverse
// steps traverse the same geometric curve end-to-start; the segment identity
// does not change.
export function routePath(steps, geoms) {
  let d = '';
  for (const step of steps) {
    const g = geoms.get(step.edgeId);
    if (!g) continue;
    const a = step.direction === 'reverse' ? g.p1 : g.p0;
    const b = step.direction === 'reverse' ? g.p0 : g.p1;
    d += `M ${a.x} ${a.y} Q ${g.ctrl.x} ${g.ctrl.y} ${b.x} ${b.y} `;
  }
  return d.trim();
}

export function directionLabel(step) {
  return step.direction === 'reverse' ? '反' : '顺';
}

export function segmentDirectionGlyphs(edge) {
  const dirs = edge.directions || [];
  if (dirs.includes('forward') && dirs.includes('reverse')) return '双向';
  if (dirs.includes('reverse')) return '仅反向';
  if (dirs.includes('forward')) return '仅顺向';
  return '未声明';
}

// routeSummary produces "E1(顺)→E2(反)" style text.
export function routeSummary(steps) {
  return (steps || []).map((s) => `${s.edgeId}(${directionLabel(s)})`).join(' → ');
}
