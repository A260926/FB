// Browser-side model editing + inference helpers.
//
// This module is intentionally dependency free and works with plain
// objects, so it can also be imported by Node tests.  It mirrors the
// semantics of src/core.mjs where the UI needs to reason about values.

export const MAX_VARIABLES = 8;
export const MAX_VALUES = 3;

export function clone(value) {
  return JSON.parse(JSON.stringify(value));
}

export function emptyVariable(id = '') {
  return {
    id,
    values: ['false', 'true'],
    parents: [],
    cpt: [[0.5, 0.5]],
  };
}

export function valueCount(variable) {
  return variable.values.length;
}

// Number of rows implied by a variable's parents (cartesian product,
// last parent varies fastest).
export function parentCombinationCount(variable, byId) {
  let total = 1;
  for (const parent of variable.parents) {
    const parentVariable = byId.get(parent);
    if (!parentVariable) return 0;
    total *= parentVariable.values.length;
  }
  return total;
}

// Build the label for each CPT row, e.g. "Rain=false, Sprinkler=false".
export function rowLabels(variable, byId) {
  const combinations = [];
  const parents = variable.parents;
  if (parents.length === 0) return ['(无父变量)'];

  const domains = parents.map((id) => byId.get(id)?.values || []);
  let total = 1;
  for (const domain of domains) total *= domain.length;

  for (let index = 0; index < total; index += 1) {
    let remainder = index;
    const parts = [];
    for (let p = parents.length - 1; p >= 0; p -= 1) {
      const size = domains[p].length;
      const value = domains[p][remainder % size];
      remainder = Math.floor(remainder / size);
      parts.unshift(`${parents[p]}=${value}`);
    }
    combinations.push(parts.join(', '));
  }
  return combinations;
}

// Resize a CPT preserving values where possible.  Resized rows are
// re-summed to 1 so the editor never leaves the model in an invalid state
// by accident; a deliberately invalid table can still be typed by hand.
export function resizeCpt(variable, byId) {
  const rows = parentCombinationCount(variable, byId);
  const columns = valueCount(variable);
  const next = [];
  for (let row = 0; row < rows; row += 1) {
    const source = variable.cpt[row] || [];
    const entries = [];
    for (let column = 0; column < columns; column += 1) {
      const value = source[column];
      entries.push(typeof value === 'number' && Number.isFinite(value) ? Math.max(0, value) : 0);
    }
    let sum = entries.reduce((a, b) => a + b, 0);
    if (sum <= 0) {
      entries.fill(1 / columns);
    } else {
      for (let column = 0; column < columns; column += 1) entries[column] /= sum;
    }
    next.push(entries);
  }
  variable.cpt = next;
}

export function softWeights(evidence, variable, index) {
  const weights = evidence.soft?.[variable.id];
  const value = weights?.[index];
  return typeof value === 'number' && Number.isFinite(value) ? value : 1;
}

// Compute edges for a simple layered layout without an external graph
// library.  Nodes are placed in declaration order; depth is the longest
// path from a root and used as the layer row.
export function layeredLayout(variables) {
  const byId = new Map(variables.map((v) => [v.id, v]));
  const depth = new Map();
  const visiting = new Set();

  const visit = (id) => {
    if (depth.has(id)) return depth.get(id);
    if (visiting.has(id)) return 0; // cycle guard (the core will reject it)
    visiting.add(id);
    const variable = byId.get(id);
    let d = 0;
    for (const parent of variable?.parents || []) {
      if (byId.has(parent)) d = Math.max(d, visit(parent) + 1);
    }
    visiting.delete(id);
    depth.set(id, d);
    return d;
  };

  for (const variable of variables) visit(variable.id);

  const layers = [];
  for (const variable of variables) {
    const d = depth.get(variable.id) || 0;
    if (!layers[d]) layers[d] = [];
    layers[d].push(variable);
  }

  const width = 240;
  const height = 120;
  const nodes = new Map();
  layers.forEach((layer, layerIndex) => {
    layer.forEach((variable, columnIndex) => {
      nodes.set(variable.id, {
        id: variable.id,
        x: (columnIndex + 1) * width - width / 2 + 60,
        y: layerIndex * height + 60,
        layer: layerIndex,
      });
    });
  });

  const edges = [];
  for (const variable of variables) {
    for (const parent of variable.parents) {
      if (nodes.has(parent) && nodes.has(variable.id)) {
        edges.push({ from: parent, to: variable.id });
      }
    }
  }

  const maxLayerWidth = Math.max(...layers.map((l) => (l ? l.length : 0)), 1);
  return {
    nodes,
    edges,
    width: maxLayerWidth * width + 120,
    height: (layers.length || 1) * height + 40,
  };
}

export function uniqueName(base, existing) {
  const taken = new Set(existing.map((v) => v.id));
  if (!taken.has(base)) return base;
  let suffix = 2;
  while (taken.has(`${base}${suffix}`)) suffix += 1;
  return `${base}${suffix}`;
}

export function makeId(prefix = 'v') {
  return `${prefix}${Math.random().toString(36).slice(2, 8)}`;
}
