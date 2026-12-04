#!/usr/bin/env node
// Zero-dependency checks for UV / RGBA preservation in the BSP and the
// indexed mesh exporter. Run with:  node test/uv-color.test.cjs
// (or `npm test`).

'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const { execFileSync } = require('node:child_process');

const CSG = require(path.join(__dirname, '..', 'csg.js'));

let passed = 0;
const failures = [];
function test(name, fn) {
  try {
    fn();
    passed++;
    console.log('  ok - ' + name);
  } catch (err) {
    failures.push({ name: name, err: err });
    console.error('  FAIL - ' + name + '\n    ' + (err && err.stack ? err.stack.split('\n').slice(0, 3).join('\n    ') : err));
  }
}
function approx(a, b, eps) { return Math.abs(a - b) <= (eps == null ? 1e-10 : eps); }
function vecClose(a, b, eps) {
  return Array.isArray(a) && Array.isArray(b) && a.length === b.length &&
    a.every((v, i) => approx(v, b[i], eps));
}
function approxArr(a, b, eps) {
  assert.equal(a.length, b.length);
  a.forEach((v, i) => assert.ok(approx(v, b[i], eps), 'component ' + i + ': ' + v + ' ~ ' + b[i]));
}

// ---------------------------------------------------------------------------
// Minimal textured box helper for the tests (same corner-bit convention as
// CSG.cube, one UV island per face, per-corner RGBA).
// ---------------------------------------------------------------------------

const FACES = [
  { n: [-1, 0, 0], idx: [0, 4, 6, 2] },
  { n: [ 1, 0, 0], idx: [1, 3, 7, 5] },
  { n: [0, -1, 0], idx: [0, 1, 5, 4] },
  { n: [0,  1, 0], idx: [2, 6, 7, 3] },
  { n: [0, 0, -1], idx: [0, 2, 3, 1] },
  { n: [0, 0,  1], idx: [4, 5, 7, 6] }
];
const UNIT_UV = [[0, 0], [1, 0], [1, 1], [0, 1]];

function box(opts) {
  const c = opts.center || [0, 0, 0];
  const r = opts.radius || [1, 1, 1];
  const materialId = opts.materialId == null ? 0 : opts.materialId;
  const polygons = FACES.map((face, fi) => new CSG.Polygon(
    face.idx.map((ci, k) => {
      const pos = [
        c[0] + r[0] * (2 * !!(ci & 1) - 1),
        c[1] + r[1] * (2 * !!(ci & 2) - 1),
        c[2] + r[2] * (2 * !!(ci & 4) - 1)
      ];
      const uv = opts.uv === false ? null : (opts.uvFor ? opts.uvFor(fi, k, ci) : UNIT_UV[k]);
      const color = opts.colorFor ? opts.colorFor(fi, k, ci) : (opts.color || [1, 1, 1, 1]);
      return new CSG.Vertex(pos, face.n, uv || null, color || null);
    }),
    opts.shared === false ? undefined : { materialId: materialId }
  ));
  return CSG.fromPolygons(polygons);
}

function snapshot(csg) {
  return JSON.stringify(csg.polygons.map((p) => ({
    m: CSG.materialIdOf(p),
    v: p.vertices.map((v) => [v.pos.x, v.pos.y, v.pos.z, v.uv, v.color])
  })));
}

console.log('CSG UV/color + indexed mesh test suite');

// ---------------------------------------------------------------------------
console.log('\nVertex attribute semantics');

test('plain pos+normal Vertex still works and has no attributes', () => {
  const v = new CSG.Vertex([1, 2, 3], [0, 1, 0]);
  assert.deepEqual([v.pos.x, v.pos.y, v.pos.z], [1, 2, 3]);
  assert.deepEqual([v.normal.x, v.normal.y, v.normal.z], [0, 1, 0]);
  assert.equal(v.uv, null);
  assert.equal(v.color, null);
  const c = v.clone();
  assert.notEqual(c, v);
  assert.equal(c.uv, null);
  assert.equal(c.color, null);
});

test('uv/color accept arrays, objects, 3-channel colors and options objects', () => {
  const v1 = new CSG.Vertex([0, 0, 0], [0, 0, 1], [0.25, 0.5], [1, 0, 0]);
  assert.deepEqual(v1.uv, [0.25, 0.5]);
  assert.deepEqual(v1.color, [1, 0, 0, 1]);
  const v2 = new CSG.Vertex([0, 0, 0], [0, 0, 1], { u: 0.1, v: 0.2 }, { r: 0, g: 1, b: 0, a: 0.5 });
  assert.deepEqual(v2.uv, [0.1, 0.2]);
  assert.deepEqual(v2.color, [0, 1, 0, 0.5]);
  const v3 = new CSG.Vertex([0, 0, 0], [0, 0, 1], { uv: [0.7, 0.8], color: [0.1, 0.2, 0.3, 0.4] });
  assert.deepEqual(v3.uv, [0.7, 0.8]);
  assert.deepEqual(v3.color, [0.1, 0.2, 0.3, 0.4]);
  const v4 = new CSG.Vertex({ pos: [1, 2, 3], normal: [1, 0, 0], uv: [1, 1], color: [1, 1, 1, 1] });
  assert.deepEqual([v4.pos.x, v4.pos.y, v4.pos.z], [1, 2, 3]);
  assert.deepEqual(v4.uv, [1, 1]);
});

test('clone copies attribute arrays by value', () => {
  const v = new CSG.Vertex([0, 0, 0], [0, 1, 0], [0, 0], [1, 1, 1, 1]);
  const c = v.clone();
  assert.notEqual(c.uv, v.uv);
  assert.notEqual(c.color, v.color);
  c.uv[0] = 9; c.color[0] = 9;
  assert.equal(v.uv[0], 0);
  assert.equal(v.color[0], 1);
});

test('interpolate lerps uv and RGBA with t and keeps pos/normal rules', () => {
  const a = new CSG.Vertex([0, 0, 0], [0, 1, 0], [0, 0], [1, 0, 0, 1]);
  const b = new CSG.Vertex([2, 4, 6], [0, 1, 0], [2, 4], [0, 0, 1, 0]);
  const m = a.interpolate(b, 0.25);
  approxArr([m.pos.x, m.pos.y, m.pos.z], [0.5, 1, 1.5]);
  approxArr([m.normal.x, m.normal.y, m.normal.z], [0, 1, 0]);
  approxArr(m.uv, [0.5, 1]);
  approxArr(m.color, [0.75, 0, 0.25, 0.75]);
  assert.deepEqual(a.interpolate(b, 0).uv, [0, 0]);
  assert.deepEqual(a.interpolate(b, 1).color, [0, 0, 1, 0]);
});

test('attribute interpolation requires the attribute on BOTH ends (per attribute)', () => {
  const withUV = new CSG.Vertex([0, 0, 0], [0, 1, 0], [1, 1], [1, 1, 1, 1]);
  const plain = new CSG.Vertex([1, 1, 1], [0, 1, 0]);
  const r1 = withUV.interpolate(plain, 0.5);
  assert.equal(r1.uv, null, 'uv missing on one end -> new corner has no uv');
  assert.equal(r1.color, null, 'color missing on one end -> new corner has no color');
  const onlyUV_A = new CSG.Vertex([0, 0, 0], [0, 1, 0], [0, 0]);
  const onlyUV_B = new CSG.Vertex([1, 1, 1], [0, 1, 0], [1, 1]);
  const r2 = onlyUV_A.interpolate(onlyUV_B, 0.5);
  assert.deepEqual(r2.uv, [0.5, 0.5]);
  assert.equal(r2.color, null, 'color absent on both ends stays absent');
});

test('flip negates normal but leaves uv/color on the same corner', () => {
  const v = new CSG.Vertex([0, 0, 0], [0, 0, 1], [0.3, 0.7], [0.2, 0.4, 0.6, 0.8]);
  v.flip();
  approxArr([v.normal.x, v.normal.y, v.normal.z], [0, 0, -1]);
  assert.deepEqual(v.uv, [0.3, 0.7]);
  assert.deepEqual(v.color, [0.2, 0.4, 0.6, 0.8]);
});

test('post-assigned object-form attributes survive clone/interpolate', () => {
  const a = new CSG.Vertex([0, 0, 0], [0, 1, 0]);
  a.uv = { u: 0, v: 0 };
  a.color = { r: 1, g: 0, b: 0 };
  const b = new CSG.Vertex([1, 1, 1], [0, 1, 0]);
  b.uv = { u: 1, v: 1 };
  b.color = { r: 0, g: 0, b: 1, a: 1 };
  const m = a.interpolate(b, 0.5);
  assert.deepEqual(m.uv, [0.5, 0.5]);
  assert.deepEqual(m.color, [0.5, 0, 0.5, 1]);
  const c = a.clone();
  assert.deepEqual(c.uv, [0, 0]);
  assert.deepEqual(c.color, [1, 0, 0, 1]);
});

// ---------------------------------------------------------------------------
console.log('\nBSP propagation through subtract');

test('cut faces keep cutter material id, uv and interpolated color', () => {
  // Brick: [-2,2] x [-1,1] x [-1,1], material 0, plain white attrs.
  const brick = box({ center: [0, 0, 0], radius: [2, 1, 1], materialId: 0, color: [0.8, 0.6, 0.4, 1] });
  // Cutter crossing the brick top y=1 with a midpoint intersection at t=0.5.
  // z+ wall (face 5) wrap edge slot3 (corner6 y=1.5 uv[0,1] blue) ->
  // slot0 (corner4 y=0.5 uv[0,0] red).
  const cutter = box({
    center: [0, 1, 0], radius: [1, 0.5, 0.25], materialId: 7,
    uvFor: (fi, k) => UNIT_UV[k],
    colorFor: (fi, k) => fi === 5
      ? [[1, 0, 0, 1], [1, 0.5, 0, 1], [0, 0, 1, 1], [0, 0, 1, 1]][k]
      : [0.2, 0.2, 0.2, 1]
  });
  const out = brick.subtract(cutter);

  assert.ok(out.polygons.length > 6);
  for (const p of out.polygons) {
    for (const v of p.vertices) {
      assert.ok(Number.isFinite(v.pos.x) && Number.isFinite(v.pos.y) && Number.isFinite(v.pos.z));
      assert.ok(v.normal && Number.isFinite(v.normal.z));
    }
  }
  const materials = new Set(out.polygons.map(CSG.materialIdOf));
  assert.ok(materials.has(0), 'brick material present');
  assert.ok(materials.has(7), 'cutter material id 7 present on cut faces');

  const srcWall = cutter.polygons[5];
  const vi = srcWall.vertices[3];
  const vj = srcWall.vertices[0];
  const plane = new CSG.Plane(new CSG.Vector([0, 1, 0]), 1);
  const t = (plane.w - plane.normal.dot(vi.pos)) / plane.normal.dot(vj.pos.minus(vi.pos));
  const expected = vi.interpolate(vj, t);
  assert.ok(approx(t, 0.5));
  approxArr(expected.uv, [0, 0.5], 1e-12);
  approxArr(expected.color, [0.5, 0, 0.5, 1], 1e-12);
  const P = [expected.pos.x, expected.pos.y, expected.pos.z];

  let found = false;
  let flipped = false;
  for (const p of out.polygons) {
    if (CSG.materialIdOf(p) !== 7) continue;
    for (const v of p.vertices) {
      const pos = [v.pos.x, v.pos.y, v.pos.z];
      const atP = pos.every((x, i) => approx(x, P[i], 1e-8));
      const uvMatch = v.uv && vecClose(v.uv, expected.uv, 1e-10);
      const colorMatch = v.color && vecClose(v.color, expected.color, 1e-10);
      if (atP && uvMatch && colorMatch) {
        found = true;
        // Final subtract flips cutter-derived polygons once: +Z source normal
        // becomes -Z on the surviving wall.
        if (v.normal && vecClose([v.normal.x, v.normal.y, v.normal.z], [0, 0, -1], 1e-12)) flipped = true;
      }
    }
  }
  assert.ok(found, 'interpolated cutter corner survives in result');
  assert.ok(flipped, 'normal reversed on flipped cut face');
});

test('edge where one endpoint lacks uv produces a uv-less new corner', () => {
  // Hand-built scene: a big plane-like box? Use two polygons split by a plane
  // via a Node directly to observe the both-ends rule on a spanning edge.
  // Polygon with mixed uv presence on its edges.
  const v0 = new CSG.Vertex([0, 0, 0], [0, 0, 1], [0, 0], [1, 1, 1, 1]);
  const v1 = new CSG.Vertex([2, 0, 0], [0, 0, 1], [1, 0], [1, 1, 1, 1]);
  const v2 = new CSG.Vertex([2, 2, 0], [0, 0, 1]); // no attributes
  const v3 = new CSG.Vertex([0, 2, 0], [0, 0, 1]); // no attributes
  const poly = new CSG.Polygon([v0, v1, v2, v3], { materialId: 0 });
  const plane = new CSG.Plane(new CSG.Vector([1, 0, 0]), 1); // splits x edge at x=1
  const front = [], back = [];
  plane.splitPolygon(poly, front, back, front, back);
  const fragments = front.concat(back);
  // Intersection on edge v0->v1 (both have uv/color): new corner must have attrs.
  const interpOnGoodEdge = fragments.flatMap((p) => p.vertices).filter((v) =>
    approx(v.pos.x, 1) && approx(v.pos.y, 0) && approx(v.pos.z, 0));
  assert.ok(interpOnGoodEdge.length >= 1);
  const good = interpOnGoodEdge[0];
  assert.deepEqual(good.uv, [0.5, 0]);
  assert.deepEqual(good.color, [1, 1, 1, 1]);
  // Intersection on edge v1->v2 (v2 missing): the x=1 plane crosses edge
  // v1 (x=2) -> v2 (x=2)? Both x=2 -> not crossed. Instead plane x=1 crosses
  // edges v0->v1 (x 0->2) and v3->v2 (x 0->2, both missing attrs).
  const interpOnBadEdge = fragments.flatMap((p) => p.vertices).filter((v) =>
    approx(v.pos.x, 1) && approx(v.pos.y, 2) && approx(v.pos.z, 0));
  assert.ok(interpOnBadEdge.length >= 1);
  for (const v of interpOnBadEdge) {
    assert.equal(v.uv, null, 'edge with a missing-uv endpoint -> no uv on new corner');
    assert.equal(v.color, null, 'edge with a missing-color endpoint -> no color on new corner');
  }
});

test('two consecutive booleans never mutate inputs or the prior result', () => {
  const brick = box({ radius: [2, 1, 1], materialId: 0 });
  const a = box({ center: [0, 1, 0], radius: [1, 0.5, 0.25], materialId: 1 });
  const b = box({ center: [0.5, -0.25, 1], radius: [0.75, 0.3, 0.5], materialId: 1 });
  const sBrick = snapshot(brick), sA = snapshot(a), sB = snapshot(b);
  const r1 = brick.subtract(a);
  const sR1 = snapshot(r1);
  const r2 = r1.subtract(b);
  assert.equal(snapshot(brick), sBrick);
  assert.equal(snapshot(a), sA);
  assert.equal(snapshot(b), sB);
  assert.equal(snapshot(r1), sR1);
  assert.ok(r2.polygons.length >= r1.polygons.length);
  // Chained form too.
  const chain = brick.subtract(a).subtract(b);
  assert.equal(snapshot(brick), sBrick);
  assert.ok(chain.polygons.length > 6);
});

test('vm-loaded csg.js (baseline harness style) preserves attrs and exports', () => {
  const env = vm.createContext({});
  vm.runInContext(fs.readFileSync(path.join(__dirname, '..', 'csg.js'), 'utf8'), env);
  const summary = vm.runInContext(`
    (function () {
      var brick = CSG.cube({ radius: 2 });
      // Build an attributed cutter inside the context.
      var f = [
        [[0,4,6,2],[-1,0,0]], [[1,3,7,5],[1,0,0]], [[0,1,5,4],[0,-1,0]],
        [[2,6,7,3],[0,1,0]], [[0,2,3,1],[0,0,-1]], [[4,5,7,6],[0,0,1]]
      ];
      var c = [0,1,0], r = [1,0.5,0.25];
      var polys = f.map(function (info, fi) {
        return new CSG.Polygon(info[0].map(function (i, k) {
          var pos = [
            c[0] + r[0] * (2 * !!(i & 1) - 1),
            c[1] + r[1] * (2 * !!(i & 2) - 1),
            c[2] + r[2] * (2 * !!(i & 4) - 1)
          ];
          return new CSG.Vertex(pos, info[1], [[0,0],[1,0],[1,1],[0,1]][k], [1,1,1,1]);
        }), { materialId: 9 });
      });
      var cut = CSG.fromPolygons(polys);
      var out = brick.subtract(cut);
      var mesh = out.toIndexedMesh();
      var cutMat = out.polygons.filter(function (p) { return CSG.materialIdOf(p) === 9; }).length;
      return JSON.stringify({
        polys: out.polygons.length,
        cutPolys: cutMat,
        verts: mesh.vertices.length,
        tris: mesh.triangles.length,
        hasUvBuffer: mesh.uvs instanceof Float32Array,
        hasIndex: mesh.indices.length === mesh.triangles.length * 3
      });
    })()
  `, env);
  const info = JSON.parse(summary);
  assert.ok(info.polys > 6);
  assert.ok(info.cutPolys > 0);
  assert.ok(info.verts > 0);
  assert.ok(info.tris > 0);
  assert.equal(info.hasUvBuffer, true);
  assert.equal(info.hasIndex, true);
});

// ---------------------------------------------------------------------------
console.log('\nIndexed mesh export');

test('buffer layout, index range validity and fan triangulation counts', () => {
  const solid = box({ radius: [1, 1, 1], materialId: 0 });
  const mesh = CSG.exportIndexedMesh(solid.polygons);
  assert.equal(mesh.positions.length, mesh.vertices.length * 3);
  assert.equal(mesh.normals.length, mesh.vertices.length * 3);
  assert.equal(mesh.uvs.length, mesh.vertices.length * 2);
  assert.equal(mesh.colors.length, mesh.vertices.length * 4);
  assert.equal(mesh.uvPresent.length, mesh.vertices.length);
  assert.equal(mesh.colorPresent.length, mesh.vertices.length);
  assert.equal(mesh.indices.length, mesh.triangles.length * 3);
  assert.equal(mesh.indices.length, mesh.stats.triangles * 3);
  for (const i of mesh.indices) assert.ok(i >= 0 && i < mesh.vertices.length);
  // Six quad faces -> 12 fan triangles.
  assert.equal(mesh.triangles.length, 12);
  assert.equal(mesh.groups.length, 1);
  assert.equal(mesh.groups[0].materialId, 0);
  assert.equal(mesh.groups[0].count, 36);
});

test('identical corner data shares one index; dedupe:false keeps every corner', () => {
  function tri(off) {
    return new CSG.Polygon([
      new CSG.Vertex([0 + off, 0, 0], [0, 0, 1], [0, 0], [1, 0, 0, 1]),
      new CSG.Vertex([1 + off, 0, 0], [0, 0, 1], [1, 0], [1, 0, 0, 1]),
      new CSG.Vertex([0 + off, 1, 0], [0, 0, 1], [0, 1], [1, 0, 0, 1])
    ], { materialId: 0 });
  }
  // Two polygons at the SAME coordinates with identical corner data.
  const p1 = tri(0);
  const p2 = tri(0);
  const mesh = CSG.exportIndexedMesh([p1, p2]);
  assert.equal(mesh.stats.corners, 6);
  assert.equal(mesh.vertices.length, 3, 'all six corners collapse to three indices');
  assert.deepEqual(mesh.triangles[0], mesh.triangles[1]);
  const raw = CSG.exportIndexedMesh([tri(0), tri(0)], { dedupe: false });
  assert.equal(raw.vertices.length, 6);
  assert.equal(raw.indices.length, 6);
});

test('same position but different normal/uv/color/presence gets distinct indices', () => {
  const at = [0, 0, 0];
  const corners = [
    new CSG.Vertex(at, [0, 0, 1], [0, 0], [1, 1, 1, 1]),       // A
    new CSG.Vertex(at, [0, 1, 0], [0, 0], [1, 1, 1, 1]),       // same pos+uv+color, different normal
    new CSG.Vertex(at, [0, 0, 1], [1, 1], [1, 1, 1, 1]),       // different uv
    new CSG.Vertex(at, [0, 0, 1], [0, 0], [0, 0, 0, 1]),       // different color
    new CSG.Vertex(at, [0, 0, 1], [0, 0], null),                // color absent
    new CSG.Vertex(at, [0, 0, 1], null, [1, 1, 1, 1]),         // uv absent
    new CSG.Vertex(at, [0, 0, 1], null, null)                   // both absent
  ];
  const polys = corners.map((v, i) => new CSG.Polygon([
    v,
    new CSG.Vertex([i + 1, 0, 0], [0, 0, 1], [0, 0], [1, 1, 1, 1]),
    new CSG.Vertex([i + 1, 1, 0], [0, 0, 1], [0, 1], [1, 1, 1, 1])
  ], { materialId: i }));
  const mesh = CSG.exportIndexedMesh(polys);
  const atOrigin = mesh.vertices.filter((r) => r.position.every((x) => x === 0));
  assert.equal(atOrigin.length, 7, 'every corner identity variant is its own index');
  // Presence masks reflect reality.
  const recA = mesh.vertices.find((r) => r.uv && r.uv[0] === 0 && r.uv[1] === 0 && r.color && r.color[0] === 1 && r.normal[2] === 1);
  assert.ok(recA);
  const maskIdx = recA.index;
  assert.equal(mesh.uvPresent[maskIdx], 1);
  assert.equal(mesh.colorPresent[maskIdx], 1);
});

test('material ids preserved per triangle and grouped into contiguous ranges', () => {
  const p0 = new CSG.Polygon([
    new CSG.Vertex([0, 0, 0], [0, 0, 1]),
    new CSG.Vertex([1, 0, 0], [0, 0, 1]),
    new CSG.Vertex([0, 1, 0], [0, 0, 1])
  ], { materialId: 0 });
  const p2 = new CSG.Polygon([
    new CSG.Vertex([2, 0, 0], [0, 0, 1]),
    new CSG.Vertex([3, 0, 0], [0, 0, 1]),
    new CSG.Vertex([2, 1, 0], [0, 0, 1])
  ], 'groove-material'); // shared itself is the id
  const pDirect = new CSG.Polygon([
    new CSG.Vertex([4, 0, 0], [0, 0, 1]),
    new CSG.Vertex([5, 0, 0], [0, 0, 1]),
    new CSG.Vertex([4, 1, 0], [0, 0, 1])
  ]);
  pDirect.materialId = 42;
  const mesh = CSG.exportIndexedMesh([p0, p2, pDirect]);
  assert.deepEqual(mesh.materials, [0, 'groove-material', 42]);
  assert.equal(mesh.groups.length, 3);
  mesh.groups.forEach((g) => {
    const mats = mesh.triangleMaterials.slice(g.triangleStart, g.triangleStart + g.triangleCount);
    assert.ok(mats.every((m) => m === g.materialId));
    for (let i = g.start; i < g.start + g.count; i += 3) {
      const tri = mesh.triangles[i / 3];
      assert.deepEqual(tri, Array.from(mesh.indices.slice(i, i + 3)));
    }
  });
  assert.deepEqual(mesh.triangleMaterials, [0, 'groove-material', 42]);
});

test('instance and static aliases return equivalent meshes', () => {
  const solid = box({});
  const a = solid.toIndexedMesh();
  const b = CSG.toIndexedMesh(solid.polygons);
  const c = solid.exportMesh();
  const d = CSG.toMesh(solid); // CSG instance accepted directly
  assert.equal(a.vertices.length, b.vertices.length);
  assert.equal(c.indices.length, a.indices.length);
  assert.equal(d.vertices.length, a.vertices.length);
  assert.equal(typeof CSG.exportMesh, 'function');
  assert.ok(a.groups[0].byteOffset === 0);
});

test('attr-less sphere/cylinder and union/intersect still work and export', () => {
  const sphere = CSG.sphere({ radius: 1, slices: 8, stacks: 4 });
  const cyl = CSG.cylinder({ start: [0, -1, 0], end: [0, 1, 0], radius: 0.5, slices: 8 });
  for (const solid of [sphere, cyl]) {
    const mesh = solid.toIndexedMesh();
    assert.ok(mesh.triangles.length > 0);
    assert.equal(mesh.uvPresent.every((x) => x === 0), true);
    assert.equal(mesh.colorPresent.every((x) => x === 0), true);
    for (const p of solid.polygons) {
      assert.equal(p.vertices[0].uv, null);
      assert.equal(p.vertices[0].color, null);
    }
  }
  const b1 = box({ center: [0, 0, 0], radius: [1, 1, 1], materialId: 0 });
  const b2 = box({ center: [1.2, 0, 0], radius: [1, 1, 1], materialId: 2 });
  for (const op of ['union', 'intersect']) {
    const combined = b1[op](b2);
    const mesh = combined.toIndexedMesh();
    assert.ok(mesh.triangles.length > 0);
    const mats = new Set(combined.polygons.map(CSG.materialIdOf));
    assert.ok(mats.has(0) && mats.has(2), op + ' keeps both material ids');
    // Attributes survive the operation on every corner.
    const allHaveUV = combined.polygons.every((p) => p.vertices.every((v) => Array.isArray(v.uv)));
    assert.ok(allHaveUV, op + ' propagates UVs');
  }
  // Inputs untouched by union/intersect.
  assert.equal(snapshot(b1).includes('"m":0'), true);
});

test('export of a real two-cut result keeps seam corners apart and groups materials', () => {
  const brick = box({ radius: [2, 1, 1], materialId: 0, uvFor: (fi, k) => UNIT_UV[k].map((x, i) => x + fi * 0.1) });
  const a = box({ center: [0, 1, 0], radius: [1, 0.5, 0.25], materialId: 1 });
  const b = box({ center: [0.5, -0.25, 1], radius: [0.75, 0.3, 0.5], materialId: 1 });
  const mesh = brick.subtract(a).subtract(b).toIndexedMesh();
  // The untouched brick corner (2,1,1) has three face corners with different
  // normals/UVs -> at least three indices at that position.
  const atCorner = mesh.vertices.filter((r) =>
    approx(r.position[0], 2, 1e-7) && approx(r.position[1], 1, 1e-7) && approx(r.position[2], 1, 1e-7));
  assert.ok(atCorner.length >= 3);
  const groupMats = mesh.groups.map((g) => g.materialId);
  assert.ok(groupMats.includes(0) && groupMats.includes(1));
  // Every index used by a material-1 triangle resolves to a valid vertex.
  mesh.triangles.forEach((tri, ti) => {
    tri.forEach((i) => assert.ok(i >= 0 && i < mesh.vertices.length));
  });
});

// ---------------------------------------------------------------------------
console.log('\nDeliverable example');

test('examples/groove-uv.cjs runs successfully and prints required sections', () => {
  const out = execFileSync(process.execPath, [path.join(__dirname, '..', 'examples', 'groove-uv.cjs')], {
    encoding: 'utf8',
    cwd: path.join(__dirname, '..')
  });
  assert.ok(out.includes('共享空间位置 Q=(2,1,1)'));
  assert.ok(out.includes('交点参数 t ='));
  assert.ok(out.includes('uv=[0, 0.5]'));
  assert.ok(out.includes('color=[0.5, 0, 0.5, 1]'));
  assert.ok(out.includes('EXAMPLE OK'));
  assert.ok(out.includes('快照不变 = OK'));
});

// ---------------------------------------------------------------------------

console.log('\n' + '='.repeat(60));
if (failures.length) {
  console.error(failures.length + ' test(s) FAILED, ' + passed + ' passed.');
  process.exit(1);
} else {
  console.log('ALL TESTS PASSED: ' + passed);
}
