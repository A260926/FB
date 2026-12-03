/**
 * Scene + verification for the optional surfaceNets geometric relaxation.
 *
 * Run:  node task_support/relax_demo.cjs
 *
 * The script builds three volumes:
 *   1. a bent pipe on a grid with unequal axis resolutions / cell sizes
 *   2. a very thin curved shell (thickness below one cell size in places)
 *   3. a level set crossing a near-flat (small-gradient) region of the field
 *
 * For each it prints moved-vertex count, maximum absolute residual and the
 * minimum triangle area, and independently re-checks that every moved vertex
 * stays strictly inside the cell that produced it and that the open (cut)
 * boundary edges do not move.
 */
"use strict";
const assert = require("node:assert/strict");
const { surfaceNets, marchingCubes, marchingTetrahedra } = require("../index");

// ---------- generic mesh measurements ----------

function faceNormal(mesh, face) {
  const a = mesh.positions[face[0]]
      , b = mesh.positions[face[1]]
      , c = mesh.positions[face[2]];
  const abx = b[0]-a[0], aby = b[1]-a[1], abz = b[2]-a[2]
      , acx = c[0]-a[0], acy = c[1]-a[1], acz = c[2]-a[2];
  return [aby*acz-abz*acy, abz*acx-abx*acz, abx*acy-aby*acx];
}

function triangleAreas(mesh) {
  return mesh.cells.map(f => {
    const n = faceNormal(mesh, f);
    return 0.5 * Math.hypot(n[0], n[1], n[2]);
  });
}

// Edges belonging to exactly one face: the open boundary of the mesh.
function boundaryEdgeVertices(mesh) {
  const edgeFaces = new Map();
  for (const f of mesh.cells) {
    for (let i = 0; i < 3; ++i) {
      const e = [f[i], f[(i+1)%3]].sort((a,b) => a-b).join(",");
      if (!edgeFaces.has(e)) edgeFaces.set(e, []);
      edgeFaces.get(e).push(1);
    }
  }
  const verts = new Set();
  for (const [e, list] of edgeFaces) {
    if (list.length === 1) {
      e.split(",").forEach(id => verts.add(+id));
    }
  }
  return verts;
}

// Smoothness proxy for shading flicker: angle (degrees) between the normals
// of the two faces sharing each interior edge. Smaller / fewer large angles
// means less normal flicker under lighting.
function edgeNormalAngles(mesh) {
  const edgeFaces = new Map();
  mesh.cells.forEach((f, fi) => {
    for (let i = 0; i < 3; ++i) {
      const e = [f[i], f[(i+1)%3]].sort((a,b) => a-b).join(",");
      if (!edgeFaces.has(e)) edgeFaces.set(e, []);
      edgeFaces.get(e).push(fi);
    }
  });
  const angles = [];
  for (const list of edgeFaces.values()) {
    if (list.length !== 2) continue;
    const n1 = faceNormal(mesh, mesh.cells[list[0]])
        , n2 = faceNormal(mesh, mesh.cells[list[1]]);
    const l1 = Math.hypot(n1[0],n1[1],n1[2])
        , l2 = Math.hypot(n2[0],n2[1],n2[2]);
    if (l1 === 0 || l2 === 0) continue;
    let cos = (n1[0]*n2[0]+n1[1]*n2[1]+n1[2]*n2[2]) / (l1*l2);
    cos = Math.max(-1, Math.min(1, cos));
    angles.push(Math.acos(cos) * 180 / Math.PI);
  }
  return angles.sort((a,b) => a-b);
}

function percentile(sorted, p) {
  return sorted[Math.min(sorted.length-1, Math.floor(sorted.length*p))];
}

// Independent trilinear evaluation at a world position: resample the eight
// corners of the owning cell straight from the user potential.
function cellCornerValues(potential, dims, bounds, cell) {
  const scale = bounds[1].map((h, k) => (h - bounds[0][k]) / dims[k]);
  const g = [];
  for (let k = 0; k < 2; ++k)
  for (let j = 0; j < 2; ++j)
  for (let i = 0; i < 2; ++i) {
    g.push(potential(
      scale[0]*(cell[0]+i) + bounds[0][0],
      scale[1]*(cell[1]+j) + bounds[0][1],
      scale[2]*(cell[2]+k) + bounds[0][2]));
  }
  return g;
}

function trilinearAt(g, u) {
  const v00 = g[0]*(1-u[0]) + g[1]*u[0]
      , v10 = g[2]*(1-u[0]) + g[3]*u[0]
      , v01 = g[4]*(1-u[0]) + g[5]*u[0]
      , v11 = g[6]*(1-u[0]) + g[7]*u[0]
      , v0  = v00*(1-u[1]) + v10*u[1]
      , v1  = v01*(1-u[1]) + v11*u[1];
  return v0*(1-u[2]) + v1*u[2];
}

function movedCount(before, after) {
  let n = 0;
  for (let i = 0; i < before.positions.length; ++i) {
    const p = before.positions[i], q = after.positions[i];
    if (Math.hypot(p[0]-q[0], p[1]-q[1], p[2]-q[2]) > 1e-15) ++n;
  }
  return n;
}

function runScene(name, dims, bounds, potential, opts) {
  const plain  = surfaceNets(dims, potential, bounds);
  const relaxed = surfaceNets(dims, potential, bounds, opts);
  const scale = bounds[1].map((h, k) => (h - bounds[0][k]) / dims[k]);

  assert.equal(relaxed.positions.length, plain.positions.length);
  // Face order and vertex indices are untouched.
  assert.deepEqual(relaxed.cells, plain.cells);
  // The opt-in diagnostic table exists only for relaxed runs.
  assert.ok(Array.isArray(relaxed.cellIndices));
  assert.equal(plain.cellIndices, undefined);

  const moved = movedCount(plain, relaxed);

  // Independent residual + cell-containment check, vertex by vertex.
  let maxResidual = 0, containmentViolations = 0;
  for (let v = 0; v < relaxed.positions.length; ++v) {
    const cell = relaxed.cellIndices[v]
        , pos  = relaxed.positions[v];
    const u = [0,0,0];
    for (let k = 0; k < 3; ++k) {
      u[k] = (pos[k] - bounds[0][k]) / scale[k] - cell[k];
      if (!(u[k] > 0 && u[k] < 1)) ++containmentViolations;
    }
    const g = cellCornerValues(potential, dims, bounds, cell);
    maxResidual = Math.max(maxResidual, Math.abs(trilinearAt(g, u)));
  }

  const areasBefore = triangleAreas(plain)
      , areasAfter  = triangleAreas(relaxed)
      , minArea     = Math.min(...areasAfter);
  assert.ok(areasAfter.every(a => a > 0), "a relaxed face collapsed to zero area");

  // No previously non-degenerate face may flip: compare normal signs.
  for (let f = 0; f < plain.cells.length; ++f) {
    const n0 = faceNormal(plain, plain.cells[f])
        , n1 = faceNormal(relaxed, relaxed.cells[f]);
    const l0 = Math.hypot(n0[0],n0[1],n0[2]);
    if (l0 === 0) continue; // was already degenerate: nothing to protect
    assert.ok(n0[0]*n1[0]+n0[1]*n1[1]+n0[2]*n1[2] >= 0,
      "face " + f + " flipped during relaxation");
  }

  // Open (cut) boundary edges: their vertices must not move.
  const boundary = boundaryEdgeVertices(plain);
  let boundaryMoved = 0;
  for (const id of boundary) {
    const p = plain.positions[id], q = relaxed.positions[id];
    if (Math.hypot(p[0]-q[0], p[1]-q[1], p[2]-q[2]) > 1e-15) ++boundaryMoved;
  }

  const ang0 = edgeNormalAngles(plain)
      , ang1 = edgeNormalAngles(relaxed);

  const report = {
    name,
    vertices: plain.positions.length,
    faces: plain.cells.length,
    moved,
    maxResidual,
    minArea,
    containmentViolations,
    boundaryVertices: boundary.size,
    boundaryMoved,
    flicker: {
      meanBefore: ang0.reduce((a,b)=>a+b,0)/ang0.length,
      meanAfter:  ang1.reduce((a,b)=>a+b,0)/ang1.length,
      p50Before:  percentile(ang0, 0.50),
      p50After:   percentile(ang1, 0.50),
      p95Before:  percentile(ang0, 0.95),
      p95After:   percentile(ang1, 0.95)
    }
  };
  assert.equal(containmentViolations, 0);
  assert.equal(boundaryMoved, 0);
  return report;
}

function printReport(r) {
  console.log("--- " + r.name);
  console.log("  vertices/faces          : " + r.vertices + " / " + r.faces);
  console.log("  moved vertices          : " + r.moved);
  console.log("  max |residual|          : " + r.maxResidual.toExponential(4));
  console.log("  min triangle area       : " + r.minArea.toExponential(4));
  console.log("  out-of-cell vertices    : " + r.containmentViolations);
  console.log("  open-edge vertices      : " + r.boundaryVertices
    + " (moved: " + r.boundaryMoved + ")");
  console.log("  edge normal angle  mean : "
    + r.flicker.meanBefore.toFixed(2) + " deg -> " + r.flicker.meanAfter.toFixed(2) + " deg");
  console.log("  edge normal angle  p50  : "
    + r.flicker.p50Before.toFixed(2) + " deg -> " + r.flicker.p50After.toFixed(2) + " deg");
  console.log("  edge normal angle  p95  : "
    + r.flicker.p95Before.toFixed(2) + " deg -> " + r.flicker.p95After.toFixed(2) + " deg");
}

// ---------- scene 1: bent pipe, unequal axis sizes ----------
// 60 x 22 x 16 cells over a non-cubic box: every axis has its own cell size.
const pipeDims = [60, 22, 16];
const pipeBounds = [[0, -5, -3.5], [15, 5, 3.5]];
function pipePotential(x, y, z) {
  const cy = 1.8 * Math.sin(x * 0.55);
  const cz = 0.6 * Math.cos(x * 0.4);
  const dy = y - cy, dz = z - cz;
  return dy*dy + dz*dz - 1.2; // tube radius ~1.1
}
const pipe = runScene("bent pipe (unequal axis cell sizes)",
  pipeDims, pipeBounds, pipePotential,
  { relax: true, relaxIterations: 3, relaxStep: 0.5 });
printReport(pipe);
assert.ok(pipe.moved > 0, "pipe: relaxation should move interior vertices");
assert.ok(pipe.flicker.meanAfter < pipe.flicker.meanBefore,
  "pipe: mean normal flicker should decrease");
assert.ok(pipe.flicker.p95After < pipe.flicker.p95Before,
  "pipe: p95 normal flicker should decrease");

// ---------- scene 2: very thin curved shell ----------
// Shell thickness 0.18 while the z cell size is 0.45: the two sheets are
// closer than one cell, forcing thin, sliver-prone surface-net triangles.
const thinDims = [40, 40, 22];
const thinBounds = [[-6, -6, -2], [6, 6, 8]];
function thinPotential(x, y, z) {
  const sheet = 2.5 + 0.8 * Math.sin(0.7*x) * Math.cos(0.6*y);
  const t = 0.18;
  const d = z - sheet;
  return d*d - t*t;
}
const thin = runScene("thin curved shell (thickness < cell size)",
  thinDims, thinBounds, thinPotential,
  { relax: true, relaxIterations: 3, relaxStep: 0.25 });
printReport(thin);
assert.ok(thin.moved > 0, "thin shell: some interior vertices should move");
assert.ok(thin.minArea > 0);
// This geometry contains structural silhouette slivers where the two sheets
// are closer than one cell: those angles cannot be removed by per-vertex
// relaxation without changing topology, so here only the hard invariants are
// required. The pipe scene above is the representative visual-quality case.

// ---------- scene 3: small-gradient cell ----------
// Saddle field w = A (x-5)(y-5)(z-5). The cell containing the saddle point
// has a zero-level crossing with real corner magnitudes (so extraction
// works), while its trilinear gradient vanishes at the centroid where the
// surface-net vertex sits: Newton projection has no usable direction there.
const flatDims = [9, 9, 9];
const flatBounds = [[0, 0, 0], [10, 10, 10]];
function flatPotential(x, y, z) {
  return 1e-6 * (x-5) * (y-5) * (z-5);
}
// A single round makes "no legal candidate" directly observable: a vertex
// that cannot be projected in that round has no chance to move.
const flatPlain   = surfaceNets(flatDims, flatPotential, flatBounds);
const flatRelaxed = surfaceNets(flatDims, flatPotential, flatBounds,
  { relax: true, relaxIterations: 1, relaxStep: 0.5 });
const flatMoved = movedCount(flatPlain, flatRelaxed);

// Independently reproduce the library's projection-feasibility decision for
// each non-boundary vertex and confirm every infeasible one stayed put.
const flatScale = flatBounds[1].map((h, k) => (h - flatBounds[0][k]) / flatDims[k]);
function flatTrilinear(g, u) {
  const v00 = g[0]*(1-u[0]) + g[1]*u[0]
      , v10 = g[2]*(1-u[0]) + g[3]*u[0]
      , v01 = g[4]*(1-u[0]) + g[5]*u[0]
      , v11 = g[6]*(1-u[0]) + g[7]*u[0]
      , v0  = v00*(1-u[1]) + v10*u[1]
      , v1  = v01*(1-u[1]) + v11*u[1]
      , dv0 = g[1]-g[0], dv1 = g[3]-g[2], dv2 = g[5]-g[4], dv3 = g[7]-g[6];
  return {
    w: v0*(1-u[2]) + v1*u[2],
    grad: [
      (dv0*(1-u[1]) + dv1*u[1])*(1-u[2]) + (dv2*(1-u[1]) + dv3*u[1])*u[2],
      (v10-v00)*(1-u[2]) + (v11-v01)*u[2],
      v1-v0
    ]
  };
}
function flatCorners(cell) {
  const g = [];
  for (let k = 0; k < 2; ++k)
  for (let j = 0; j < 2; ++j)
  for (let i = 0; i < 2; ++i) {
    g.push(flatPotential(
      flatScale[0]*(cell[0]+i), flatScale[1]*(cell[1]+j), flatScale[2]*(cell[2]+k)));
  }
  return g;
}
const FLAT_EPS = 1e-9;
const clampLocal = u => u.map(x => Math.min(1-FLAT_EPS, Math.max(FLAT_EPS, x)));
// Same damped-Newton projection and gradient floor as the library.
function flatProject(g, p) {
  let q = p.slice();
  for (let it = 0; it < 8; ++it) {
    const t = flatTrilinear(g, q);
    const g2 = t.grad.reduce((a,b) => a+b*b, 0);
    if (g2 <= 1e-20) return null;
    if (Math.abs(t.w) <= 1e-12) return q;
    const a = t.w / g2;
    const nq = clampLocal(q.map((x, kk) => x - a*t.grad[kk]));
    if (Math.abs(flatTrilinear(g, nq).w) >= Math.abs(t.w)) return q;
    q = nq;
  }
  return q;
}
const fAdj = Array.from({length: flatPlain.positions.length}, () => new Set());
for (const f of flatPlain.cells) {
  for (let a = 0; a < 3; ++a)
    for (let b = 0; b < 3; ++b)
      if (a !== b) fAdj[f[a]].add(f[b]);
}
let infeasible = 0, infeasibleMoved = 0, zeroGradient = 0;
flatPlain.positions.forEach((p, vi) => {
  const cell = flatRelaxed.cellIndices[vi];
  const u = [0,1,2].map(k =>
    (p[k] - flatBounds[0][k]) / flatScale[k] - cell[k]);
  if (flatTrilinear(flatCorners(cell), u).grad.reduce((a,b) => a+b*b, 0) <= 1e-20) {
    ++zeroGradient;
  }
  const onBoundary = cell.some((c, k) => c === 0 || c === flatDims[k]-2);
  if (onBoundary || fAdj[vi].size === 0) return;
  let tx = 0, ty = 0, tz = 0;
  for (const nb of fAdj[vi]) {
    const nc = flatRelaxed.cellIndices[nb]
        , np = flatPlain.positions[nb];
    const nu = [0,1,2].map(k =>
      (np[k] - flatBounds[0][k]) / flatScale[k] - nc[k]);
    tx += nc[0] + nu[0]; ty += nc[1] + nu[1]; tz += nc[2] + nu[2];
  }
  const inv = 1 / fAdj[vi].size;
  const target = clampLocal([tx*inv-cell[0], ty*inv-cell[1], tz*inv-cell[2]]);
  if (flatProject(flatCorners(cell), target) === null) {
    ++infeasible;
    const q = flatRelaxed.positions[vi];
    if (Math.hypot(p[0]-q[0], p[1]-q[1], p[2]-q[2]) > 1e-15) ++infeasibleMoved;
  }
});
console.log("--- near-flat level set (small-gradient cells)");
console.log("  vertices/faces          : " + flatPlain.positions.length
  + " / " + flatPlain.cells.length);
console.log("  zero-gradient vertices  : " + zeroGradient);
console.log("  moved vertices          : " + flatMoved);
console.log("  no-legal-candidate verts: " + infeasible
  + " (of which moved: " + infeasibleMoved + ")");
assert.ok(zeroGradient > 0, "the scene must contain genuinely zero-gradient cells");
assert.equal(infeasibleMoved, 0,
  "a vertex with no legal candidate must keep its original coordinate");

// ---------- option / default-output contract ----------
// No options, relax:false and zero iterations all leave positions untouched,
// and the default return value carries no extra keys.
const ref = surfaceNets(pipeDims, pipePotential, pipeBounds);
assert.deepEqual(surfaceNets(pipeDims, pipePotential, pipeBounds, { relax: false }), ref);
assert.deepEqual(
  surfaceNets(pipeDims, pipePotential, pipeBounds,
    { relax: true, relaxIterations: 0 }).positions,
  ref.positions);
assert.deepEqual(Object.keys(ref).sort(), ["cells", "positions"]);

// A custom iteration count / step are honoured and never crash.
const custom = surfaceNets(pipeDims, pipePotential, pipeBounds,
  { relax: true, relaxIterations: 2, relaxStep: 0.1 });
assert.equal(custom.cells.length, ref.cells.length);

// The other extraction entry points keep their original call shape.
const mc = marchingCubes([16,16,16], (x,y,z) => x*x+y*y+z*z-50,
  [[-8,-8,-8],[8,8,8]]);
const mt = marchingTetrahedra([16,16,16], (x,y,z) => x*x+y*y+z*z-50,
  [[-8,-8,-8],[8,8,8]]);
assert.ok(mc.positions.length > 0 && mt.positions.length > 0);
assert.equal(mc.cellIndices, undefined);
assert.equal(mt.cellIndices, undefined);

console.log("\nAll relaxation scene checks passed.");
