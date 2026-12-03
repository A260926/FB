const assert = require('node:assert/strict');
const fs = require('fs'), vm = require('vm'), path = require('path');
const env = vm.createContext({});
vm.runInContext(fs.readFileSync(path.join(__dirname, '..', 'csg.js'), 'utf8'), env);
const CSG = env.CSG;
const V = (a) => new CSG.Vector(a), C = (a) => new CSG.Color(a);

// Legacy vertices only: export must still work, uv/color slots all null.
const plain = CSG.cube({ radius: 1 }).subtract(CSG.cube({ center: [.6, 0, 0], radius: .5 }));
const m = plain.toIndexedMesh();
assert.equal(m.indices.length % 3, 0);
assert.equal(m.materialIds.length, m.indices.length / 3);
assert.ok(m.uvs.every((s) => s === null));
assert.ok(m.colors.every((s) => s === null));
assert.ok(m.indices.every((i) => Number.isInteger(i) && i < m.positions.length / 3));
// Cube corners are shared across three faces with equal normals per face...
// hard edges keep them split, so vertex count stays well above 8
assert.ok(m.positions.length / 3 > 8);

// Attribute-bearing boxes through union and intersect as well.
function box(cx, id) {
  const q = (pts, n, uvs, cols) => new CSG.Polygon(
    pts.map((p, i) => new CSG.Vertex(V(p), V(n), uvs[i], C(cols[i]))), id);
  const s = .6, u = [[0, 0], [1, 0], [1, 1], [0, 1]];
  const col = [[.2, .4, .6, 1], [.4, .4, .6, 1], [.6, .4, .6, 1], [.8, .4, .6, 1]];
  const h = (x, y, z) => [cx + x * s, y * s, z * s];
  return CSG.fromPolygons([
    q([h(-1, -1, -1), h(-1, -1, 1), h(-1, 1, 1), h(-1, 1, -1)], [-1, 0, 0], u, col),
    q([h(1, -1, -1), h(1, 1, -1), h(1, 1, 1), h(1, -1, 1)], [1, 0, 0], u, col),
    q([h(-1, -1, -1), h(1, -1, -1), h(1, -1, 1), h(-1, -1, 1)], [0, -1, 0], u, col),
    q([h(-1, 1, -1), h(-1, 1, 1), h(1, 1, 1), h(1, 1, -1)], [0, 1, 0], u, col),
    q([h(-1, -1, -1), h(-1, 1, -1), h(1, 1, -1), h(1, -1, -1)], [0, 0, -1], u, col),
    q([h(-1, -1, 1), h(1, -1, 1), h(1, 1, 1), h(-1, 1, 1)], [0, 0, 1], u, col)
  ]);
}
const a = box(-.3, 7), b = box(.3, 9);
for (const op of ['union', 'intersect', 'subtract']) {
  const r = a[op](b);
  assert.ok(r.toPolygons().length > 0);
  // Every result corner on an attribute-bearing polygon keeps full data.
  for (const p of r.toPolygons()) {
    for (const v of p.vertices) {
      assert.ok(v.uv && v.color, op + ' lost an attribute');
      assert.ok(Number.isFinite(v.uv.x) && Number.isFinite(v.color.a));
    }
  }
  const mesh = r.toIndexedMesh();
  assert.ok(mesh.uvs.every((s) => s !== null), op + ' export lost UVs');
  assert.ok(mesh.colors.every((s) => s !== null), op + ' export lost colors');
  assert.deepEqual([...new Set(mesh.materialIds)].sort(), [7, 9]);
}

// Inputs untouched by all three ops.
const snap = (c) => JSON.stringify(c.toPolygons().map((p) => ({
  s: p.shared, v: p.vertices.map((x) => [
    x.pos.x, x.pos.y, x.pos.z, x.normal.x, x.normal.y, x.normal.z,
    x.uv && [x.uv.x, x.uv.y], x.color && [x.color.r, x.color.g, x.color.b, x.color.a]])
})));
const sa = snap(a), sb = snap(b);
a.union(b); a.intersect(b); a.subtract(b);
assert.equal(snap(a), sa);
assert.equal(snap(b), sb);

// flip() on a polygon reverses winding and flips normals but keeps attrs.
const poly = a.toPolygons()[0].clone();
const before = {
  pos: poly.vertices[0].pos.clone(),
  nx: poly.vertices[0].normal.x,
  uvx: poly.vertices[0].uv.x,
  colr: poly.vertices[0].color.r
};
poly.flip();
const after0 = poly.vertices[poly.vertices.length - 1];
assert.ok([after0.pos.x, after0.pos.y, after0.pos.z].every(
  (d, k) => d === [before.pos.x, before.pos.y, before.pos.z][k]));
assert.equal(after0.uv.x, before.uvx);
assert.equal(after0.color.r, before.colr);
assert.equal(after0.normal.x, -before.nx);

console.log('SANITY legacy-export + union/intersect/subtract attrs + immutability + flip: OK');
