// Topology aware Loop subdivision example.
//
// Usage: node examples/topology.mjs <output.json>
//
// The input is a non-indexed triangle cage with explicit control point identities:
//   - component A is two triangles sharing one geometric edge; the corners on that edge are
//     duplicated buffer entries (a UV seam) but reference the same loopVertexIds,
//   - component B is an independent triangle whose first vertex sits exactly on component A's
//     first vertex but uses a different identity, so the two components never connect.
//
// The file stores the input and the two round topology aware result as plain JSON:
//   { input: { positions, uv, loopVertexIds }, result: { positions, uv, loopVertexIds } }

import { writeFileSync } from 'node:fs';
import { BufferGeometry, Float32BufferAttribute } from 'three';
import { LoopSubdivision } from '../src/index.js';

const outputPath = process.argv[2];
if (! outputPath) {
    console.error('Usage: node examples/topology.mjs <output.json>');
    process.exit(1);
}

// Component A: faces (0,1,2) and (0,2,3), corners of shared edge are duplicated for the UV seam.
// Component B: face (10,11,12), vertex 10 coincides geometrically with vertex 0 but stays separate.
const positions = [
    // component A, face 0
    0, 0, 0,
    1, 0, 0,
    0, 1, 0,
    // component A, face 1 (seam duplicates identity 0 and 2, introduces identity 3)
    0, 0, 0,
    0, 1, 0,
    -1, 1, 0,
    // component B, disconnected even though its first point is at the same coordinate
    0, 0, 0,
    0, -1, 0,
    1, -1, 0,
];

const uv = [
    0, 0, 1, 0, 0, 1,
    5, 5, 5, 6, 4, 6,
    2, 2, 3, 2, 2, 3,
];

const loopVertexIds = [
    0, 1, 2,
    0, 2, 3,
    10, 11, 12,
];

const geometry = new BufferGeometry();
geometry.setAttribute('position', new Float32BufferAttribute(positions, 3));
geometry.setAttribute('uv', new Float32BufferAttribute(uv, 2));
geometry.computeVertexNormals();
geometry.userData.loopVertexIds = loopVertexIds;

// Two rounds in one request; split:false keeps the serialized cage compact and fully controlled.
const result = LoopSubdivision.modify(geometry, 2, { topologyAware: true, split: false });

const payload = {
    input: {
        positions,
        uv,
        loopVertexIds,
    },
    result: {
        positions: Array.from(result.attributes.position.array),
        uv: Array.from(result.attributes.uv.array),
        loopVertexIds: Array.from(result.userData.loopVertexIds),
    },
};

writeFileSync(outputPath, JSON.stringify(payload));
console.log(`topology example written to ${outputPath} (${result.attributes.position.count / 3} result triangles)`);
