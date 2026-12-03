// Headless (plain Node, no browser) example.
//
// Builds a brick-shaped block whose top face has a deliberate UV seam: the
// same 3D seam positions are emitted by two quads carrying two different UV
// islands (and two linear color gradients). Two cutter boxes then carve
// grooves into opposite faces of the block.
//
// The script prints:
//   1. the two UV sets surviving at one shared seam position after indexing,
//   2. the cutter-side material id and the interpolated UV / linear color at
//      a BSP intersection corner on a freshly cut groove wall,
//   3. a cut corner on the shell side that stays missing UV and color,
//   4. proof that two chained booleans never mutate the inputs or the first
//      result.
//
// Run: node examples/uv-seam-block.cjs

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const env = vm.createContext({});
vm.runInContext(
  fs.readFileSync(path.join(__dirname, '..', 'csg.js'), 'utf8'),
  env
);
const CSG = env.CSG;

const V = (a) => new CSG.Vector(a);
const C = (a) => new CSG.Color(a);
const EPS = 1e-9;

function close(a, b) {
  return Math.abs(a - b) < EPS;
}
function closeVec(a, b) {
  return a.length === b.length && a.every((d, k) => close(d, b[k]));
}
function closePoint(p, xyz) {
  return close(p.x, xyz[0]) && close(p.y, xyz[1]) && close(p.z, xyz[2]);
}
function vec4(obj) {
  return [obj.r, obj.g, obj.b, obj.a];
}

function quad(points, normal, uvs, colors, materialId) {
  const vertices = points.map((p, i) => new CSG.Vertex(
    V(p),
    V(normal),
    uvs ? [uvs[i][0], uvs[i][1]] : null,
    colors ? C(colors[i]) : null
  ));
  return new CSG.Polygon(vertices, materialId);
}

// ---------------------------------------------------------------------------
// Block: half size 2. The top face (z = +2) is split into two quads along
// x = 0, and the two halves use disjoint UV islands so the seam is real.
// Every face lists its corners explicitly with outward winding.
// ---------------------------------------------------------------------------

const H = 2;
const SHELL_MATERIAL = 1;
const blockPolygons = [
  // x = -H
  quad([[-H, -H, -H], [-H, -H, H], [-H, H, H], [-H, H, -H]],
    [-1, 0, 0], null, null, SHELL_MATERIAL),
  // x = +H
  quad([[H, -H, -H], [H, H, -H], [H, H, H], [H, -H, H]],
    [1, 0, 0], null, null, SHELL_MATERIAL),
  // y = -H
  quad([[-H, -H, -H], [H, -H, -H], [H, -H, H], [-H, -H, H]],
    [0, -1, 0], null, null, SHELL_MATERIAL),
  // y = +H
  quad([[-H, H, -H], [-H, H, H], [H, H, H], [H, H, -H]],
    [0, 1, 0], null, null, SHELL_MATERIAL),
  // z = -H
  quad([[-H, -H, -H], [-H, H, -H], [H, H, -H], [H, -H, -H]],
    [0, 0, -1], null, null, SHELL_MATERIAL)
];

// Left top island: UVs 0..1 over x in [-2, 0].
blockPolygons.push(quad(
  [[-H, -H, H], [0, -H, H], [0, H, H], [-H, H, H]],
  [0, 0, 1],
  [[0, 0], [1, 0], [1, 1], [0, 1]],
  [[1, .1, .1, 1], [1, .9, .1, 1], [1, .9, .9, 1], [1, .1, .9, 1]],
  SHELL_MATERIAL
));
// Right top island: UVs 3..4 over x in [0, 2]. Same seam positions, new UVs.
blockPolygons.push(quad(
  [[0, -H, H], [H, -H, H], [H, H, H], [0, H, H]],
  [0, 0, 1],
  [[3, 0], [4, 0], [4, 1], [3, 1]],
  [[.1, .2, 1, 1], [.9, .2, 1, 1], [.9, .8, 1, 1], [.1, .8, 1, 1]],
  SHELL_MATERIAL
));
const block = CSG.fromPolygons(blockPolygons);

// ---------------------------------------------------------------------------
// Cutters: boxes poking through opposite faces along the x axis. Every
// cutter corner carries a UV and a linear color; red ramps 0 -> 1 along x.
// Corners are named by their xyz signs and each face is listed with outward
// winding plus face-local UVs [0,0] [1,0] [1,1] [0,1].
// ---------------------------------------------------------------------------

function cutterBox(center, radius, materialId) {
  const [cx, cy, cz] = center;
  const [rx, ry, rz] = radius;
  const p = {
    '000': [cx - rx, cy - ry, cz - rz],
    '100': [cx + rx, cy - ry, cz - rz],
    '110': [cx + rx, cy + ry, cz - rz],
    '010': [cx - rx, cy + ry, cz - rz],
    '001': [cx - rx, cy - ry, cz + rz],
    '101': [cx + rx, cy - ry, cz + rz],
    '111': [cx + rx, cy + ry, cz + rz],
    '011': [cx - rx, cy + ry, cz + rz]
  };
  const faceUV = [[0, 0], [1, 0], [1, 1], [0, 1]];
  const faces = [
    { idx: ['000', '001', '011', '010'], n: [-1, 0, 0] },
    { idx: ['100', '110', '111', '101'], n: [1, 0, 0] },
    { idx: ['000', '100', '101', '001'], n: [0, -1, 0] },
    { idx: ['010', '011', '111', '110'], n: [0, 1, 0] },
    { idx: ['000', '010', '110', '100'], n: [0, 0, -1] },
    { idx: ['001', '101', '111', '011'], n: [0, 0, 1] }
  ];
  return CSG.fromPolygons(faces.map((f) => {
    const points = f.idx.map((k) => p[k]);
    const colors = points.map((q) => {
      const xfrac = (q[0] - (cx - rx)) / (2 * rx);
      return [xfrac, .3, .7, 1];
    });
    return quad(points, f.n, faceUV, colors, materialId);
  }));
}

const CUTTER_A_MATERIAL = 11;
const CUTTER_B_MATERIAL = 22;
const cutA = cutterBox([-1.5, 0, 0], [1, .5, .5], CUTTER_A_MATERIAL);
const cutB = cutterBox([+1.5, 0, 0], [1, .5, .5], CUTTER_B_MATERIAL);

// ---------------------------------------------------------------------------
// Vertex-level checks: interpolation needs the attribute on both endpoints,
// flips keep the corner attributes, and the legacy two-arg constructor works.
// ---------------------------------------------------------------------------

const full = new CSG.Vertex(V([0, 0, 0]), V([0, 1, 0]), [0, 0], C([1, 0, 0, 1]));
const noUv = new CSG.Vertex(V([1, 0, 0]), V([0, 1, 0]), null, C([0, 1, 0, 1]));
const noColor = new CSG.Vertex(V([1, 0, 0]), V([0, 1, 0]), [2, 2], null);

const missingUv = full.interpolate(noUv, .5);
assert.equal(missingUv.uv, null, 'edge with a UV-less endpoint must drop UV');
assert.ok(closeVec(vec4(missingUv.color), [.5, .5, 0, 1]), 'color still interpolates');

const missingColor = full.interpolate(noColor, .5);
assert.equal(missingColor.color, null, 'edge with a color-less endpoint must drop color');
assert.ok(closeVec([missingColor.uv.x, missingColor.uv.y], [1, 1]), 'UV still interpolates');

const flipped = full.clone();
flipped.flip();
assert.ok(closeVec([flipped.normal.x, flipped.normal.y, flipped.normal.z], [0, -1, 0]));
assert.ok(closeVec([flipped.uv.x, flipped.uv.y], [0, 0]), 'flip keeps UV on the corner');
assert.ok(closeVec(vec4(flipped.color), [1, 0, 0, 1]), 'flip keeps color on the corner');

const legacy = new CSG.Vertex(V([0, 0, 0]), V([1, 0, 0]));
assert.equal(legacy.uv, null);
assert.equal(legacy.color, null);
assert.equal(legacy.interpolate(legacy.clone(), .3).uv, null);
assert.equal(legacy.interpolate(legacy.clone(), .3).color, null);

// ---------------------------------------------------------------------------
// Two chained booleans, with snapshots proving nothing is mutated.
// ---------------------------------------------------------------------------

function snapshot(csg) {
  return JSON.stringify(csg.toPolygons().map((p) => ({
    shared: p.shared,
    vertices: p.vertices.map((v) => ({
      pos: [v.pos.x, v.pos.y, v.pos.z],
      normal: [v.normal.x, v.normal.y, v.normal.z],
      uv: v.uv ? [v.uv.x, v.uv.y] : null,
      color: v.color ? vec4(v.color) : null
    }))
  })));
}

const before = {
  block: snapshot(block),
  cutA: snapshot(cutA),
  cutB: snapshot(cutB)
};
const once = block.subtract(cutA);
const onceSnapshot = snapshot(once);
const twice = once.subtract(cutB);

assert.equal(snapshot(block), before.block, 'block input mutated');
assert.equal(snapshot(cutA), before.cutA, 'cutter A input mutated');
assert.equal(snapshot(cutB), before.cutB, 'cutter B input mutated');
assert.equal(snapshot(once), onceSnapshot, 'first boolean result mutated by the second');

// ---------------------------------------------------------------------------
// 1. UV seam: one shared position must still expose two UV sets after export.
// ---------------------------------------------------------------------------

const mesh = twice.toIndexedMesh();
assert.equal(mesh.indices.length % 3, 0);
assert.equal(mesh.materialIds.length, mesh.indices.length / 3);
assert.ok(mesh.indices.every((i) => i < mesh.positions.length / 3));

function indicesAt(x, y, z) {
  const found = [];
  for (let i = 0; i < mesh.positions.length / 3; i++) {
    if (close(mesh.positions[i * 3], x) &&
        close(mesh.positions[i * 3 + 1], y) &&
        close(mesh.positions[i * 3 + 2], z)) {
      found.push(i);
    }
  }
  return found;
}

const seamPoint = [0, -H, H];
const seamIndices = indicesAt(...seamPoint);
const seamUVs = seamIndices.map((i) => [mesh.uvs[i * 2], mesh.uvs[i * 2 + 1]]);
assert.ok(seamUVs.some((uv) => close(uv[0], 1) && close(uv[1], 0)), 'left island UV lost');
assert.ok(seamUVs.some((uv) => close(uv[0], 3) && close(uv[1], 0)), 'right island UV lost');
assert.ok(seamIndices.length >= 2, 'seam corners were welded into one index');

console.log('== UV seam at position', seamPoint, '==');
seamUVs.forEach((uv, k) => {
  console.log('  indexed vertex #' + seamIndices[k] + ' uv = (' + uv[0] + ', ' + uv[1] + ')');
});

// ---------------------------------------------------------------------------
// 2. Fresh cut faces keep the cutter material; intersection corners carry
//    interpolated UV and linear color.
//
// Cutter A runs x in [-2.5, -0.5] and the block plane x = -2 splits its
// x-directed edges at t = (-2 - -2.5) / 2 = 0.25. The corner
// (-2, -0.5, 0.5) appears on the flipped y- and z+ groove walls.
// ---------------------------------------------------------------------------

function cornersAt(csg, materialId, xyz) {
  const hits = [];
  for (const polygon of csg.toPolygons()) {
    if (polygon.shared !== materialId) continue;
    for (const v of polygon.vertices) {
      if (closePoint(v.pos, xyz)) hits.push({ polygon, v });
    }
  }
  return hits;
}

const cutPointA = [-2, -.5, .5];
const cutHitsA = cornersAt(twice, CUTTER_A_MATERIAL, cutPointA);
assert.equal(cutHitsA.length, 2, 'expected the corner on two groove walls');

const expectedA = [
  { normal: [0, 1, 0], uv: [.25, 1] },    // flipped y- wall, edge UV (1,1) -> (0,1)
  { normal: [0, 0, -1], uv: [.25, 0] }    // flipped z+ wall, edge UV (0,0) -> (1,0)
];
console.log('\n== Cutter A cut corner at', cutPointA, '(t = 0.25) ==');
for (const { polygon, v } of cutHitsA) {
  const n = [polygon.plane.normal.x, polygon.plane.normal.y, polygon.plane.normal.z];
  const want = expectedA.find((e) =>
    e.normal.every((d, k) => close(d, n[k])));
  assert.ok(want, 'unexpected cut wall normal ' + n);
  assert.ok(closeVec([v.uv.x, v.uv.y], want.uv), 'interpolated UV mismatch');
  assert.ok(closeVec(vec4(v.color), [.25, .3, .7, 1]), 'interpolated color mismatch');
  console.log('  material ' + polygon.shared +
    '  normal = (' + n.join(', ') + ')' +
    '  uv = (' + v.uv.x + ', ' + v.uv.y + ')' +
    '  color = (' + vec4(v.color).join(', ') + ')');
}

// Cutter B mirrors it at x = 2 with t = 0.75.
const cutPointB = [2, -.5, .5];
const cutHitsB = cornersAt(twice, CUTTER_B_MATERIAL, cutPointB);
assert.equal(cutHitsB.length, 2);
const expectedB = [
  { normal: [0, 1, 0], uv: [.75, 1] },
  { normal: [0, 0, -1], uv: [.75, 0] }
];
for (const { polygon, v } of cutHitsB) {
  const n = [polygon.plane.normal.x, polygon.plane.normal.y, polygon.plane.normal.z];
  const want = expectedB.find((e) =>
    e.normal.every((d, k) => close(d, n[k])));
  assert.ok(want);
  assert.ok(closeVec([v.uv.x, v.uv.y], want.uv), 'interpolated UV mismatch');
  assert.ok(closeVec(vec4(v.color), [.75, .3, .7, 1]), 'interpolated color mismatch');
}
console.log('  mirrored cutter B corner ' + JSON.stringify(cutPointB) +
  ' checks at t = 0.75: uv ' + JSON.stringify(expectedB.map((e) => e.uv)) +
  ', color (0.75, 0.3, 0.7, 1)');

// ---------------------------------------------------------------------------
// 3. The same 3D position on the shell side has no UV / color: the shell
//    polygon endpoints lacked the attributes, so the split corners do too.
// ---------------------------------------------------------------------------

const shellHits = cornersAt(twice, SHELL_MATERIAL, cutPointA);
assert.ok(shellHits.length >= 1, 'shell ring around the groove missing');
for (const { polygon, v } of shellHits) {
  assert.equal(v.uv, null, 'shell corner must not inherit cutter UV');
  assert.equal(v.color, null, 'shell corner must not inherit cutter color');
  console.log('\n== Shell-side corner at the same position, material ' +
    polygon.shared + ': uv = ' + v.uv + ', color = ' + v.color + ' ==');
}

// ---------------------------------------------------------------------------
// 4. The indexed mesh keeps every material id, including both cutters.
// ---------------------------------------------------------------------------

const materials = Array.from(new Set(mesh.materialIds)).sort((a, b) => a - b);
assert.deepEqual(materials, [SHELL_MATERIAL, CUTTER_A_MATERIAL, CUTTER_B_MATERIAL]);
console.log('\n== Indexed mesh ==');
console.log('  vertices = ' + mesh.positions.length / 3 +
  '  triangles = ' + mesh.indices.length / 3 +
  '  material ids = ' + JSON.stringify(materials));
console.log('  seam position ' + JSON.stringify(seamPoint) +
  ' maps to indices ' + JSON.stringify(seamIndices) + ' (not welded)');

console.log('\nALL CHECKS PASSED');
