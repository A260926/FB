/**
 * Exercises the shorten-then-freeze round handling. A coarse grid sampling an
 * oscillating field produces sliver faces that a large relaxation step would
 * flip, and a raised step floor (via RELAX_MIN_STEP) forces the implementation
 * past step shortening into per-round vertex freezing instead of simply
 * shrinking the step until the problem disappears.
 *
 * Set the override before requiring the library.
 */
"use strict";
process.env.RELAX_MIN_STEP = "0.3";
const assert = require("node:assert/strict");
const { surfaceNets } = require("../index");

const dims = [10, 12, 14], bounds = [[-5, -5, -5], [5, 5, 5]];
function pot(x, y, z) {
  return Math.sin(2.9*x) * Math.cos(2.3*y) + Math.sin(2.1*z) - 0.2;
}

const plain   = surfaceNets(dims, pot, bounds);
const relaxed = surfaceNets(dims, pot, bounds,
  { relax: true, relaxIterations: 3, relaxStep: 0.95 });

// Topology is untouched.
assert.deepEqual(relaxed.cells, plain.cells);
assert.equal(relaxed.positions.length, plain.positions.length);

function normal(mesh, face) {
  const a = mesh.positions[face[0]], b = mesh.positions[face[1]], c = mesh.positions[face[2]];
  const abx=b[0]-a[0],aby=b[1]-a[1],abz=b[2]-a[2],acx=c[0]-a[0],acy=c[1]-a[1],acz=c[2]-a[2];
  return [aby*acz-abz*acy, abz*acx-abx*acz, abx*acy-aby*acx];
}

// No originally non-degenerate face flips or collapses even on freeze rounds.
let flips = 0, collapses = 0;
for (const f of plain.cells) {
  const n0 = normal(plain, f), n1 = normal(relaxed, f);
  if (Math.hypot(n0[0], n0[1], n0[2]) === 0) continue;
  if (n0[0]*n1[0]+n0[1]*n1[1]+n0[2]*n1[2] < 0) ++flips;
  if (Math.hypot(n1[0], n1[1], n1[2]) === 0) ++collapses;
}
assert.equal(flips, 0);
assert.equal(collapses, 0);

// Every vertex stays in the cell that produced it.
const scale = bounds[1].map((h, k) => (h - bounds[0][k]) / dims[k]);
for (let v = 0; v < relaxed.positions.length; ++v) {
  const c = relaxed.cellIndices[v], p = relaxed.positions[v];
  for (let k = 0; k < 3; ++k) {
    const u = (p[k] - bounds[0][k]) / scale[k] - c[k];
    assert.ok(u > 0 && u < 1, "vertex left its owning cell");
  }
}

// The open boundary stays pinned.
const edgeFaces = new Map();
for (const f of plain.cells) for (let i = 0; i < 3; ++i) {
  const e = [f[i], f[(i+1)%3]].sort((a,b) => a-b).join(",");
  edgeFaces.set(e, (edgeFaces.get(e) || 0) + 1);
}
for (const [e, count] of edgeFaces) if (count === 1) {
  for (const id of e.split(",")) {
    const p = plain.positions[+id], q = relaxed.positions[+id];
    assert.equal(Math.hypot(p[0]-q[0], p[1]-q[1], p[2]-q[2]), 0,
      "open edge moved under the freeze path");
  }
}

// Freezing must not paralyze the whole mesh: the well-behaved majority still
// moves, while at least one interior vertex is held back by a freeze round.
let moved = 0, interiorHeld = 0, boundaryCount = 0;
relaxed.cellIndices.forEach((c, vi) => {
  const onBoundary = c.some((cv, k) => cv === 0 || cv === dims[k]-2);
  const p = plain.positions[vi], q = relaxed.positions[vi];
  const same = Math.hypot(p[0]-q[0], p[1]-q[1], p[2]-q[2]) <= 1e-15;
  if (onBoundary) { ++boundaryCount; assert.ok(same, "boundary vertex moved"); }
  else if (same) ++interiorHeld;
  else ++moved;
});
assert.ok(moved > 0, "freeze handling paralyzed the mesh");
assert.ok(interiorHeld > 0, "expected at least one interior vertex held by freezing");
console.log("freeze-path checks passed: " + moved + " moved, " + interiorHeld
  + " interior vertices held, " + boundaryCount + " boundary pinned "
  + "(RELAX_MIN_STEP=" + process.env.RELAX_MIN_STEP + ")");
