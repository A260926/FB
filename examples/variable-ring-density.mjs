/**
 * Variable-density ring bands: `capsule` and `cylinder` given a per-ring
 * `ringSegments` count instead of one global `nx`, so rounded ends can be
 * sampled denser than the straight middle without T-junction cracks.
 *
 * Prints, straight from the typed arrays: actual points per ring, geometric
 * edge adjacency (seam duplicates welded by position), winding consistency,
 * and the uv values on both sides of the split seam.
 *
 * Run: node examples/variable-ring-density.mjs
 */
import assert from "node:assert/strict";
import { capsule, cylinder } from "../index.js";

const fmt = (x) => (Object.is(x, -0) ? 0 : x).toFixed(4);

/** One canonical id per spatial position, welding coincident vertices. */
function canonicalVertexIds(positions) {
  const idAt = new Map();
  const ids = [];
  for (let i = 0; i < positions.length / 3; i++) {
    const key = [0, 1, 2]
      .map((k) => fmt(positions[i * 3 + k]))
      .join(",");
    let id = idAt.get(key);
    if (id === undefined) {
      id = idAt.size;
      idAt.set(key, id);
    }
    ids.push(id);
  }
  return ids;
}

/** Actual points per parallel ring, poles and caps called out separately. */
function reportRings({ positions, normals }, { caps }) {
  const rings = new Map();
  for (let i = 0; i < positions.length / 3; i++) {
    const x = positions[i * 3];
    const y = positions[i * 3 + 1];
    const z = positions[i * 3 + 2];
    const radius = Math.hypot(x, z);
    // Cap vertices carry the flat (0, ±1, 0) normal; body rings don't
    const kind =
      caps && Math.abs(normals[i * 3 + 1]) > 0.5
        ? radius < 1e-4
          ? "cap center"
          : "cap rim"
        : radius < 1e-4
          ? "pole"
          : "ring";
    const key = `${fmt(y)} ${kind}`;
    if (!rings.has(key)) rings.set(key, { y, kind, radius, count: 0 });
    rings.get(key).count++;
  }

  for (const { y, kind, radius, count } of [...rings.values()].sort(
    (a, b) => a.y - b.y || a.kind.localeCompare(b.kind),
  )) {
    const note =
      kind === "ring"
        ? `${count - 1} segments + u=1 seam column`
        : kind === "pole"
          ? "single vertex, no coincident ring"
          : "vertices";
    console.log(
      `    y=${fmt(y)} r=${fmt(radius)} ${kind.padEnd(10)} ${String(count).padStart(2)} ${note}`,
    );
  }
}

/** Geometric edge adjacency, winding consistency and degenerate-triangle check. */
function reportEdges({ positions, cells }) {
  const ids = canonicalVertexIds(positions);
  // Canonical positions: first vertex seen for each id
  const canonPositions = new Float32Array((Math.max(...ids) + 1) * 3);
  ids.forEach((id, i) => {
    canonPositions[id * 3] = positions[i * 3];
    canonPositions[id * 3 + 1] = positions[i * 3 + 1];
    canonPositions[id * 3 + 2] = positions[i * 3 + 2];
  });

  const edges = new Map(); // "lo-hi" -> directed [a, b] pairs
  let minArea = Infinity;
  for (let t = 0; t < cells.length; t += 3) {
    const tri = [ids[cells[t]], ids[cells[t + 1]], ids[cells[t + 2]]];
    assert(
      tri[0] !== tri[1] && tri[1] !== tri[2] && tri[2] !== tri[0],
      "zero-area sliver: repeated canonical vertex",
    );

    const [ax, ay, az] = [0, 1, 2].map((k) => canonPositions[tri[0] * 3 + k]);
    const [bx, by, bz] = [0, 1, 2].map((k) => canonPositions[tri[1] * 3 + k]);
    const [cx, cy, cz] = [0, 1, 2].map((k) => canonPositions[tri[2] * 3 + k]);
    const cross = [
      (by - ay) * (cz - az) - (bz - az) * (cy - ay),
      (bz - az) * (cx - ax) - (bx - ax) * (cz - az),
      (bx - ax) * (cy - ay) - (by - ay) * (cx - ax),
    ];
    const area = Math.hypot(...cross) / 2;
    minArea = Math.min(minArea, area);

    for (let e = 0; e < 3; e++) {
      const a = tri[e];
      const b = tri[(e + 1) % 3];
      const key = a < b ? `${a}-${b}` : `${b}-${a}`;
      if (!edges.has(key)) edges.set(key, []);
      edges.get(key).push([a, b]);
    }
  }
  assert(minArea > 0, "zero-area triangle");

  const adjacency = new Map();
  let oriented = true;
  for (const directed of edges.values()) {
    adjacency.set(directed.length, (adjacency.get(directed.length) ?? 0) + 1);
    if (directed.length === 2) {
      const [[a, b], [c, d]] = directed;
      if (!(a === d && b === c)) oriented = false;
    }
  }
  for (const count of adjacency.keys()) {
    assert(count <= 2, `edge shared by ${count} triangles`);
  }
  assert(oriented, "inconsistent winding across a shared edge");

  return { edges, adjacency, minArea };
}

/** Uv pairs of coincident seam vertices (u = 0 and u = 1), per ring. */
function reportSeamUvs({ positions, uvs }) {
  const ids = canonicalVertexIds(positions);
  const byId = new Map();
  ids.forEach((id, i) => {
    if (!byId.has(id)) byId.set(id, []);
    byId.get(id).push(i);
  });

  const pairs = [];
  for (const vertices of byId.values()) {
    if (vertices.length !== 2) continue;
    const [a, b] = vertices;
    const pair = [
      [uvs[a * 2], uvs[a * 2 + 1]],
      [uvs[b * 2], uvs[b * 2 + 1]],
    ].sort((p, q) => p[0] - q[0]);
    if (pair[0][0] === pair[1][0]) continue; // same u: not a seam pair
    pairs.push({ y: positions[a * 3 + 1], pair });
  }

  for (const { y, pair } of pairs.sort((a, b) => a.y - b.y)) {
    console.log(
      `    y=${fmt(y)}: u=0 side (${pair[0].map(fmt).join(", ")}) | u=1 side (${pair[1].map(fmt).join(", ")})`,
    );
  }
  return pairs;
}

function reportArrays({ positions, normals, uvs, cells }) {
  console.log(
    `  arrays: positions ${positions.constructor.name}(${positions.length})` +
      ` normals ${normals.constructor.name}(${normals.length})` +
      ` uvs ${uvs.constructor.name}(${uvs.length})` +
      ` cells ${cells.constructor.name}(${cells.length})`,
  );
  console.log(
    `  vertices: ${positions.length / 3}, triangles: ${cells.length / 3}`,
  );
}

// -----------------------------------------------------------------------------

console.log("capsule — ringSegments [5, 9, 3] (roundSegments 1, ny 2, full turn)");
const cap = capsule({ roundSegments: 1, ny: 2, ringSegments: [5, 9, 3] });
reportArrays(cap);
console.log("  rings (actual points):");
reportRings(cap, { caps: false });

const capEdges = reportEdges(cap);
console.log(`  min triangle area: ${fmt(capEdges.minArea)} (no zero-area)`);
console.log(
  `  geometric edges (seam welded): ${capEdges.edges.size}, adjacency ` +
    [...capEdges.adjacency.entries()]
      .sort()
      .map(([count, n]) => `${count} triangle${count > 1 ? "s" : ""}: ${n}`)
      .join(", ") +
    " — closed surface, full-turn edges joined",
);
assert.deepEqual([...capEdges.adjacency.keys()], [2]);

console.log("  seam uv pairs (one vertex at u=0 and u=1 each):");
const seamPairs = reportSeamUvs(cap);
assert.equal(seamPairs.length, 3);
for (const { pair } of seamPairs) {
  assert.equal(pair[0][0], 0);
  assert.equal(pair[1][0], 1);
  assert.equal(pair[0][1], pair[1][1]);
}

console.log();
console.log("cylinder — ringSegments [4, 9, 6] (ny 2, phi 270°, caps on)");
const cyl = cylinder({ phi: Math.PI * 1.5, ny: 2, ringSegments: [4, 9, 6] });
reportArrays(cyl);
console.log("  rings (actual points):");
reportRings(cyl, { caps: true });

const cylEdges = reportEdges(cyl);
console.log(`  min triangle area: ${fmt(cylEdges.minArea)} (no zero-area)`);
console.log(
  `  geometric edges: ${cylEdges.edges.size}, adjacency ` +
    [...cylEdges.adjacency.entries()]
      .sort()
      .map(([count, n]) => `${count} triangle${count > 1 ? "s" : ""}: ${n}`)
      .join(", ") +
    " — count 1 are the two open sweep sides (body + cap radials)",
);
assert.equal(cylEdges.adjacency.get(1), 8);
assert(cylEdges.adjacency.get(2) > 0);

console.log("\nOK");
