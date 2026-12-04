#!/usr/bin/env node
// Browser-free demo for UV / RGBA-preserving CSG and the indexed mesh export.
//
// Scene:
//   * a textured brick (4 x 2 x 2) whose six faces each own a UV-island in a
//     texture atlas, so every brick edge is a UV seam (the same spatial corner
//     carries several unrelated UV sets and normals);
//   * groove A cut into the TOP face (material id 1, cutter UVs/colors);
//   * groove B cut into the FRONT (+Z) face (material id 1 as well, but a
//     second cutter object with its own corner data).
//
// Run:  node examples/groove-uv.cjs
//
// The script asserts the behavior described in the task and prints:
//   1. the two (actually three) UV sets sharing the untouched brick corner
//      (2, 1, 1), as produced by the corner-aware index export;
//   2. one exact edge-intersection interpolation on a newly exposed cut face
//      of groove A (parameter t, position, UV and linear RGBA);
//   3. material groups / index stats of the exported indexed mesh;
//   4. immutability checks after two consecutive subtractions.

'use strict';

const assert = require('node:assert/strict');
const path = require('node:path');
const CSG = require(path.join(__dirname, '..', 'csg.js'));

const EPS = 1e-9;
function approx(a, b, eps) { return Math.abs(a - b) <= (eps == null ? 1e-12 : eps); }
function approxVec(a, b, eps) {
  return a.every((v, i) => approx(v, b[i], eps));
}
function fmt(n, digits) {
  const d = digits == null ? 6 : digits;
  const s = Number(n.toFixed(d));
  return String(s);
}
function fmtVec(v, digits) {
  return '[' + v.map((x) => fmt(x, digits)).join(', ') + ']';
}
function samePos(a, b, eps) {
  return approx(a[0], b[0], eps) && approx(a[1], b[1], eps) && approx(a[2], b[2], eps);
}

// ---------------------------------------------------------------------------
// Box construction. Corner index bits follow CSG.cube: bit0 = +x,
// bit1 = +y, bit2 = +z. FACE_DEFS uses the same outward winding as CSG.cube.
// ---------------------------------------------------------------------------

const BOX_FACES = [
  { name: 'x-', normal: [-1, 0, 0], indices: [0, 4, 6, 2] },
  { name: 'x+', normal: [ 1, 0, 0], indices: [1, 3, 7, 5] },
  { name: 'y-', normal: [0, -1, 0], indices: [0, 1, 5, 4] },
  { name: 'y+', normal: [0,  1, 0], indices: [2, 6, 7, 3] },
  { name: 'z-', normal: [0, 0, -1], indices: [0, 2, 3, 1] },
  { name: 'z+', normal: [0, 0,  1], indices: [4, 5, 7, 6] }
];

function cornerPosition(center, radius, index) {
  return [
    center[0] + radius[0] * (2 * !!(index & 1) - 1),
    center[1] + radius[1] * (2 * !!(index & 2) - 1),
    center[2] + radius[2] * (2 * !!(index & 4) - 1)
  ];
}

// Build an axis-aligned box as a CSG solid. `attrFor(faceIndex, cornerSlot,
// cornerIndex, position)` returns `{ uv: [u,v], color: [r,g,b,a] }` (either
// may be null) for every polygon corner. Every polygon gets
// `shared = { materialId }`, which the BSP carries through all splits.
function createBox(options) {
  const center = options.center || [0, 0, 0];
  const radius = Array.isArray(options.radius) ? options.radius : [options.radius, options.radius, options.radius];
  const materialId = options.materialId == null ? 0 : options.materialId;
  const attrFor = options.attrFor || function () { return { uv: null, color: null }; };

  const polygons = BOX_FACES.map(function (face, fi) {
    const vertices = face.indices.map(function (ci, k) {
      const pos = cornerPosition(center, radius, ci);
      const attr = attrFor(fi, k, ci, pos, face.name);
      return new CSG.Vertex(pos, face.normal, attr.uv || null, attr.color || null);
    });
    return new CSG.Polygon(vertices, { materialId: materialId, face: face.name });
  });
  return CSG.fromPolygons(polygons);
}

// Unit-square UVs in each face's winding order: slot k -> (0,0),(1,0),(1,1),(0,1).
const UNIT_UV = [[0, 0], [1, 0], [1, 1], [0, 1]];

// ---------------------------------------------------------------------------
// 1. The brick: six atlas islands with distinct offsets (UV seams everywhere)
//    and a different linear tint per face.
// ---------------------------------------------------------------------------

const ATLAS_SCALE = 0.30;
function brickAttrs(fi, k) {
  const col = fi % 3;
  const row = Math.floor(fi / 3);
  const originU = 0.02 + col * 0.34;
  const originV = 0.02 + row * 0.34;
  const uv = [
    originU + ATLAS_SCALE * UNIT_UV[k][0],
    originV + ATLAS_SCALE * UNIT_UV[k][1]
  ];
  // Warm brick tints, linear RGBA, opaque.
  const tints = [
    [0.72, 0.42, 0.30, 1], // x-
    [0.80, 0.48, 0.34, 1], // x+
    [0.60, 0.34, 0.26, 1], // y- (bottom)
    [0.88, 0.58, 0.40, 1], // y+ (top)
    [0.66, 0.38, 0.28, 1], // z- (back)
    [0.84, 0.52, 0.36, 1]  // z+ (front)
  ];
  return { uv: uv, color: tints[fi] };
}

const brick = createBox({
  center: [0, 0, 0],
  radius: [2, 1, 1],
  materialId: 0,
  attrFor: brickAttrs
});

// ---------------------------------------------------------------------------
// 2. Groove A: long slot cut from the TOP (y+) face.
//    center [0,1,0], radius [1,0.5,0.25] -> y in [0.5,1.5], crossing the
//    brick top y=1 exactly at t=0.5 on every vertical cutter edge.
//    Its z+ wall (face 5) carries a red->blue corner gradient so the
//    mid-edge intersection has an exactly predictable interpolated value.
// ---------------------------------------------------------------------------

const GROOVE_MATERIAL = 1;

function grooveAAttrs(fi, k) {
  const uv = UNIT_UV[k].slice();
  let color = [0.95, 0.95, 0.95, 1];
  if (fi === 5) {
    // z+ wall order [corner4 (y- end), corner5, corner7 (y+ end), corner6].
    // The target edge is slot 3 (corner6: uv [0,1], blue) -> slot 0
    // (corner4: uv [0,0], red), i.e. the wrap edge k=3 -> k=0.
    const wallColors = [
      [1.0, 0.0, 0.0, 1.0], // slot 0 / corner4: red
      [1.0, 0.5, 0.0, 1.0], // slot 1 / corner5: orange
      [0.0, 0.0, 1.0, 1.0], // slot 2 / corner7: blue
      [0.0, 0.0, 1.0, 1.0]  // slot 3 / corner6: blue
    ];
    color = wallColors[k];
  } else if (fi === 3) {
    color = [0.2, 0.8, 0.2, 1];
  } else {
    color = [0.15, 0.15, 0.2, 1];
  }
  return { uv: uv, color: color };
}

const grooveA = createBox({
  center: [0, 1.0, 0],
  radius: [1, 0.5, 0.25],
  materialId: GROOVE_MATERIAL,
  attrFor: grooveAAttrs
});

// ---------------------------------------------------------------------------
// 3. Groove B: slot cut from the FRONT (z+) face.
//    center [0.5,-0.25,1], radius [0.75,0.3,0.5] -> z in [0.5,1.5], crossing
//    the brick front z=1 at t=0.5. Kept disjoint from groove A.
// ---------------------------------------------------------------------------

function grooveBAttrs(fi, k) {
  return {
    uv: UNIT_UV[k].slice(),
    color: fi === 3
      ? [[0.1, 0.9, 0.4, 1], [0.1, 0.9, 0.4, 1], [0.05, 0.5, 0.9, 1], [0.05, 0.5, 0.9, 1]][k]
      : [0.1, 0.1, 0.14, 1]
  };
}

const grooveB = createBox({
  center: [0.5, -0.25, 1.0],
  radius: [0.75, 0.3, 0.5],
  materialId: GROOVE_MATERIAL,
  attrFor: grooveBAttrs
});

// ---------------------------------------------------------------------------
// Immutability snapshots (deep, serialization-based).
// ---------------------------------------------------------------------------

function snapshot(csg) {
  return JSON.stringify(csg.polygons.map(function (p) {
    return {
      materialId: CSG.materialIdOf(p),
      vertices: p.vertices.map(function (v) {
        return [
          v.pos.x, v.pos.y, v.pos.z,
          v.normal ? v.normal.x : null, v.normal ? v.normal.y : null, v.normal ? v.normal.z : null,
          v.uv ? v.uv.map(function (x) { return x; }) : null,
          v.color ? v.color.map(function (x) { return x; }) : null
        ];
      })
    };
  }));
}

const snapBrick0 = snapshot(brick);
const snapA0 = snapshot(grooveA);
const snapB0 = snapshot(grooveB);

// Two consecutive Boolean computations; each operation clones its inputs.
const afterFirst = brick.subtract(grooveA);
const snapAfterFirst = snapshot(afterFirst);
const result = afterFirst.subtract(grooveB);

assert.equal(snapshot(brick), snapBrick0, 'brick input must not change');
assert.equal(snapshot(grooveA), snapA0, 'groove A input must not change');
assert.equal(snapshot(grooveB), snapB0, 'groove B input must not change');
assert.equal(snapshot(afterFirst), snapAfterFirst, 'first result must not change after second boolean');
assert.notEqual(result, afterFirst);

// ---------------------------------------------------------------------------
// Export indexed mesh (corner-identity deduplication + material groups).
// ---------------------------------------------------------------------------

const mesh = result.toIndexedMesh();

// Basic buffer integrity.
assert.ok(mesh.positions.length === mesh.vertices.length * 3);
assert.ok(mesh.normals.length === mesh.vertices.length * 3);
assert.ok(mesh.uvs.length === mesh.vertices.length * 2);
assert.ok(mesh.colors.length === mesh.vertices.length * 4);
assert.equal(mesh.indices.length, mesh.triangles.length * 3);
for (const idx of mesh.indices) {
  assert.ok(idx >= 0 && idx < mesh.vertices.length, 'index in range');
}
assert.equal(mesh.triangleMaterials.length, mesh.triangles.length);
for (const g of mesh.groups) {
  assert.equal(g.count, g.triangleCount * 3);
  assert.equal(g.byteOffset, g.start * mesh.indices.BYTES_PER_ELEMENT);
  // The triangle range backing this group is all of the group's material.
  const mats = mesh.triangleMaterials.slice(g.triangleStart, g.triangleStart + g.triangleCount);
  assert.ok(mats.every((m) => m === g.materialId));
}
// Group index ranges cover the whole index buffer without overlap.
assert.equal(mesh.groups.reduce((n, g) => n + g.count, 0), mesh.indices.length);

// Map each canonical vertex index to the set of material ids drawn with it.
const materialsAtVertex = mesh.vertices.map(() => new Set());
mesh.triangles.forEach(function (tri, ti) {
  const m = mesh.triangleMaterials[ti];
  tri.forEach(function (vi) { materialsAtVertex[vi].add(m); });
});

function recordsAtPosition(p, eps) {
  return mesh.vertices.filter(function (rec) { return samePos(rec.position, p, eps || EPS); });
}

// ---------------------------------------------------------------------------
// Report 1: UV seam at the untouched brick corner Q = (2,1,1), where the
// x+, y+ and z+ faces meet. Position-only merging would collapse these three
// corners into one index; the corner-aware export keeps all three.
// ---------------------------------------------------------------------------

const Q = [2, 1, 1];
const seamRecords = recordsAtPosition(Q, 1e-7);

console.log('============================================================');
console.log(' 凹槽 UV / RGBA 贯穿 BSP 与索引导出 — 无浏览器示例 (Node)');
console.log('============================================================');
console.log('');
console.log('[场景] 积木 radius=[2,1,1] materialId=0；');
console.log('       顶面切槽 A center=[0,1,0] radius=[1,0.5,0.25] materialId=1；');
console.log('       前面切槽 B center=[0.5,-0.25,1] radius=[0.75,0.3,0.5] materialId=1。');
console.log('');
console.log('[导出] 多边形=' + mesh.stats.polygons + ' 三角形=' + mesh.stats.triangles +
  ' 角引用=' + mesh.stats.corners + ' 去重后索引顶点=' + mesh.stats.vertices +
  ' indexType=' + mesh.indexType);
console.log('[材质组] ' + mesh.groups.map(function (g) {
  return 'material ' + g.materialId + ': ' + g.triangleCount + ' tris / indices[' +
    g.start + '..' + (g.start + g.count - 1) + ']';
}).join('；'));
console.log('');

console.log('---- 1) 共享空间位置 Q=(2,1,1) 上的两套(三套) UV ----');
console.log('       该点是积木 x+ / y+ / z+ 三个面的公共角，UV 图集各占一岛（硬边+UV 接缝）。');
seamRecords.forEach(function (rec) {
  console.log('  index #' + String(rec.index).padStart(4) +
    '  normal=' + fmtVec(rec.normal, 3) +
    '  uv=' + (rec.uv ? fmtVec(rec.uv, 4) : 'null') +
    '  color=' + (rec.color ? fmtVec(rec.color, 3) : 'null') +
    '  materials=' + Array.from(materialsAtVertex[rec.index]).join(','));
});
assert.ok(seamRecords.length >= 3, 'seam corner must keep at least three distinct indices');
const seamUVs = new Set(seamRecords.map((r) => JSON.stringify(r.uv)));
assert.ok(seamUVs.size >= 2, 'shared position must print at least two distinct UV sets');

// Naive position-only merge would produce exactly one corner at Q.
const positionOnlyKeys = new Set(mesh.vertices.map((r) => r.position.map((x) => keyNum(x)).join('|')));
function keyNum(x) { return Object.is(x, -0) ? 0 : x; }
const naiveAtQ = new Set(seamRecords.map((r) => r.position.join('|'))).size;
console.log('       朴素“按位置合并”在 Q 只会得到 ' + naiveAtQ + ' 个顶点，抹掉 ' +
  seamRecords.length + ' 套角数据；本导出按 位置+法线+属性存在性+属性值 去重，保留 ' +
  seamRecords.length + ' 个索引。');
console.log('       全局：按位置合并仅 ' + positionOnlyKeys.size + ' 个位置，角感知去重保留 ' +
  mesh.vertices.length + ' 个角索引。');
console.log('');

// ---------------------------------------------------------------------------
// Report 2: exact intersection interpolation on groove A's new cut face.
// Target edge: groove A z+ wall (BOX_FACES[5]) wrap edge slot 3 (corner6,
// y=1.5, uv=[0,1], color blue) -> slot 0 (corner4, y=0.5, uv=[0,0],
// color red), crossed by the brick top plane y=1 at t=0.5.
// ---------------------------------------------------------------------------

const wallFaceA = grooveA.polygons[5]; // z+ cutter wall, original (unmodified)
const vi = wallFaceA.vertices[3];      // corner6: (-1, 1.5, 0.25)
const vj = wallFaceA.vertices[0];      // corner4: (-1, 0.5, 0.25)
const brickTopPlane = new CSG.Plane(new CSG.Vector([0, 1, 0]), 1);
const tIntersect = (brickTopPlane.w - brickTopPlane.normal.dot(vi.pos)) /
  brickTopPlane.normal.dot(vj.pos.minus(vi.pos));
const expectedCorner = vi.interpolate(vj, tIntersect);
const P = [expectedCorner.pos.x, expectedCorner.pos.y, expectedCorner.pos.z];

console.log('---- 2) 新切面（槽 A 的 z+ 壁，materialId=1）上的交点插值 ----');
console.log('  输入边端点（同一多边形的两个角）:');
console.log('    A 端 vi slot3/corner6: pos=' + fmtVec([vi.pos.x, vi.pos.y, vi.pos.z], 4) +
  ' normal=' + fmtVec([vi.normal.x, vi.normal.y, vi.normal.z], 2) +
  ' uv=' + fmtVec(vi.uv, 2) + ' color=' + fmtVec(vi.color, 2));
console.log('    B 端 vj slot0/corner4: pos=' + fmtVec([vj.pos.x, vj.pos.y, vj.pos.z], 4) +
  ' normal=' + fmtVec([vj.normal.x, vj.normal.y, vj.normal.z], 2) +
  ' uv=' + fmtVec(vj.uv, 2) + ' color=' + fmtVec(vj.color, 2));
console.log('  切面平面 y=1；交点参数 t = (w - n·vi) / n·(vj - vi) = ' + fmt(tIntersect, 10));
console.log('  期望新角（与 BSP splitPolygon 同一 interpolate 调用）:');
console.log('    pos=' + fmtVec(P, 6));
console.log('    normal=' + fmtVec([expectedCorner.normal.x, expectedCorner.normal.y, expectedCorner.normal.z], 6));
console.log('    uv=' + fmtVec(expectedCorner.uv, 6) + '  (线性: [0,1] -> [0,0] @t)');
console.log('    color=' + fmtVec(expectedCorner.color, 6) + '  (线性 RGBA: 蓝->红 @t)');

// Find the corner as it actually survives in the final BSP result polygons.
const resultCornersAtP = [];
result.polygons.forEach(function (p) {
  const m = CSG.materialIdOf(p);
  p.vertices.forEach(function (v) {
    const pos = [v.pos.x, v.pos.y, v.pos.z];
    if (samePos(pos, P, 1e-8)) {
      resultCornersAtP.push({
        materialId: m,
        pos: pos,
        normal: v.normal ? [v.normal.x, v.normal.y, v.normal.z] : null,
        uv: v.uv ? v.uv.slice() : null,
        color: v.color ? v.color.slice() : null
      });
    }
  });
});

console.log('  最终布尔结果中位于 P 的角（含槽壁/端壁/积木面在棱线处的不同角）:');
let cutterInterpFound = false;
let flippedNormalOk = false;
resultCornersAtP.forEach(function (c) {
  console.log('    material=' + String(c.materialId).padStart(2) +
    ' normal=' + (c.normal ? fmtVec(c.normal, 2) : 'null') +
    ' uv=' + (c.uv ? fmtVec(c.uv, 6) : 'null') +
    ' color=' + (c.color ? fmtVec(c.color, 4) : 'null'));
  if (c.materialId === GROOVE_MATERIAL && c.uv &&
      approxVec(c.uv, expectedCorner.uv, 1e-10) &&
      c.color && approxVec(c.color, expectedCorner.color, 1e-10)) {
    cutterInterpFound = true;
    // The cutter z+ wall is incorporated into A-B with reversed orientation:
    // its source normal was +Z, so the surviving corner normal must be -Z,
    // while uv/color still describe the very same corner.
    if (c.normal && approxVec(c.normal, [0, 0, -1], 1e-12)) flippedNormalOk = true;
  }
});
assert.ok(cutterInterpFound, 'cutter cut-face corner must carry the interpolated UV/color');
assert.ok(flippedNormalOk, 'flipped cut face must reverse the normal while keeping UV/color');
console.log('  翻面校验: 该角源法线 +Z -> 结果法线 -Z（绕序/法线反转），UV 与 RGBA 不变 = ' +
  (flippedNormalOk ? 'OK' : 'FAIL'));

// And the same corner is reachable through the exported index buffer.
const meshAtP = recordsAtPosition(P, 1e-8);
const exportedInterp = meshAtP.find(function (r) {
  return r.uv && approxVec(r.uv, expectedCorner.uv, 1e-10) &&
         r.color && approxVec(r.color, expectedCorner.color, 1e-10);
});
assert.ok(exportedInterp, 'exported mesh must contain the interpolated cut-face corner');
console.log('  导出索引网格中对应 canonical corner: index #' + exportedInterp.index +
  ' -> uv=' + fmtVec(exportedInterp.uv, 6) + ' color=' + fmtVec(exportedInterp.color, 6) +
  ' materials=' + Array.from(materialsAtVertex[exportedInterp.index]).join(','));
console.log('  校验: t≈0.5、uv=[0,0.5]、color=[0.5,0,0.5,1] —— ' +
  (approx(tIntersect, 0.5, 1e-12) &&
   approxVec(expectedCorner.uv, [0, 0.5], 1e-12) &&
   approxVec(expectedCorner.color, [0.5, 0, 0.5, 1], 1e-12) ? 'OK' : 'MISMATCH'));
console.log('');

// ---------------------------------------------------------------------------
// Report 3 (bonus): groove B front-face crossing interpolation, same rule.
// ---------------------------------------------------------------------------

const wallFaceB = grooveB.polygons[3]; // y+ wall, order [i2(k0,z=.5), i6(k1,z=1.5), ...]
const bi = wallFaceB.vertices[0];
const bj = wallFaceB.vertices[1];
const frontPlane = new CSG.Plane(new CSG.Vector([0, 0, 1]), 1);
const tb = (frontPlane.w - frontPlane.normal.dot(bi.pos)) /
  frontPlane.normal.dot(bj.pos.minus(bi.pos));
const expectedB = bi.interpolate(bj, tb);
console.log('---- 3) 第二面切槽 B（前面 z+）交点插值抽检 ----');
console.log('  边 z=.5 -> z=1.5 被积木前面 z=1 截取: t=' + fmt(tb, 10) +
  ' 新角 pos=' + fmtVec([expectedB.pos.x, expectedB.pos.y, expectedB.pos.z], 6) +
  ' uv=' + fmtVec(expectedB.uv, 6) + ' color=' + fmtVec(expectedB.color, 6));
const bFound = result.polygons.some(function (p) {
  if (CSG.materialIdOf(p) !== GROOVE_MATERIAL) return false;
  return p.vertices.some(function (v) {
    return samePos([v.pos.x, v.pos.y, v.pos.z],
      [expectedB.pos.x, expectedB.pos.y, expectedB.pos.z], 1e-8) &&
      v.uv && approxVec(v.uv, expectedB.uv, 1e-10);
  });
});
assert.ok(bFound, 'groove B intersection interpolation must survive');
console.log('  结果中找到该插值角: ' + (bFound ? 'OK' : 'FAIL'));
console.log('');

// ---------------------------------------------------------------------------
// Final assertions on material propagation + immutability already checked.
// ---------------------------------------------------------------------------

const resultMaterials = new Set(result.polygons.map(CSG.materialIdOf));
assert.ok(resultMaterials.has(0), 'brick material 0 survives');
assert.ok(resultMaterials.has(GROOVE_MATERIAL), 'cutter material 1 survives on cut faces');
const cutFaceCount = result.polygons.filter((p) => CSG.materialIdOf(p) === GROOVE_MATERIAL).length;
assert.ok(cutFaceCount >= 8, 'both grooves expose several cutter-side polygons, got ' + cutFaceCount);

console.log('---- 4) 不变性 / 材质 ----');
console.log('  两次连续 subtract 后: brick / grooveA / grooveB 快照不变 = OK；');
console.log('  第一次结果 afterFirst 在第二次布尔后快照不变 = OK；');
console.log('  结果多边形材质集合 = [' + Array.from(resultMaterials).join(', ') + ']；');
console.log('  cutter 侧新切面多边形数 = ' + cutFaceCount +
  '（这些面保留 cutter 的 materialId 与角 UV/color）。');
console.log('');
console.log('============================================================');
console.log(' EXAMPLE OK: UV/color preserved through BSP, seam indices kept');
console.log('============================================================');
