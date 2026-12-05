/* Deterministic schematic layout helpers (shared by UI and tests). */

export const GATE_W = 88;
export const GATE_H = 56;

/** Assign x/y to every source and gate that lacks one, in a readable grid. */
export function assignLayout(project) {
  const sources = project.sources ?? [];
  const gates = project.gates ?? [];
  sources.forEach((source, index) => {
    if (typeof source.x === 'number' && typeof source.y === 'number') return;
    source.x = 36;
    source.y = 64 + index * 88;
  });
  gates.forEach((gate, index) => {
    if (typeof gate.x === 'number' && typeof gate.y === 'number') return;
    gate.x = 230 + (index % 3) * 210;
    gate.y = 64 + Math.floor(index / 3) * 120;
  });
  return project;
}

/** True when nodes do not overlap (used by tests and by the UI to sanity-check). */
export function layoutIsClear(project) {
  const boxes = [];
  for (const gate of project.gates ?? []) {
    boxes.push({ id: gate.id, x: gate.x, y: gate.y, w: GATE_W, h: GATE_H });
  }
  for (const source of project.sources ?? []) {
    boxes.push({ id: source.net, x: source.x, y: source.y, w: GATE_W, h: 46 });
  }
  for (let i = 0; i < boxes.length; i += 1) {
    for (let j = i + 1; j < boxes.length; j += 1) {
      const a = boxes[i];
      const b = boxes[j];
      const overlapX = a.x < b.x + b.w && a.x + a.w > b.x;
      const overlapY = a.y < b.y + b.h && a.y + a.h > b.y;
      if (overlapX && overlapY) return { ok: false, a: a.id, b: b.id };
    }
  }
  return { ok: true };
}
