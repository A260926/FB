// Target checks for topology aware Loop subdivision.
//
// Every check() argument is a plain assertion function: check(condition, message?).
// Cases are registered as { group, name, run(check) } and split across the three groups
// identity / corners / continuation required by task_support/config.json.

import { BufferGeometry, Float32BufferAttribute } from 'three';
import { LoopSubdivision } from '../src/index.js';

const PARAMS = { topologyAware: true, split: false };
const EPS = 1e-6;

// ---------------------------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------------------------

function buildGeometry({ positions, uv, ids, index, morph, relative = false, groups, colors, normals }) {
    const geometry = new BufferGeometry();
    geometry.setAttribute('position', new Float32BufferAttribute(positions, 3));
    if (uv) geometry.setAttribute('uv', new Float32BufferAttribute(uv, 2));
    if (colors) geometry.setAttribute('color', new Float32BufferAttribute(colors, 3));
    if (normals) geometry.setAttribute('normal', new Float32BufferAttribute(normals, 3));
    else geometry.computeVertexNormals();
    if (index) geometry.setIndex(index);
    if (ids) geometry.userData.loopVertexIds = ids;
    if (morph) {
        geometry.morphAttributes.position = [ new Float32BufferAttribute(morph, 3) ];
        geometry.morphTargetsRelative = relative;
    }
    if (groups) for (const group of groups) geometry.addGroup(group.start, group.count, group.materialIndex);
    return geometry;
}

function arrayOf(attribute) {
    return Array.from(attribute.array);
}

function near(check, actual, expected, epsilon = EPS, label = '') {
    check(actual.length === expected.length, `${label} length ${actual.length} != ${expected.length}`);
    for (let i = 0; i < actual.length; i++) {
        check(Math.abs(actual[i] - expected[i]) <= epsilon, `${label}[${i}] ${actual[i]} != ${expected[i]}`);
    }
}

/** Rename one id array through an id -> id map, returning a fresh array. */
function renameIds(ids, map) {
    return ids.map((id) => map.get(id));
}

// ---------------------------------------------------------------------------------------------
// Independent scalar reference for one topology aware smooth round.
// Plain arrays / Maps only, no reuse of the library internals.
// ---------------------------------------------------------------------------------------------

function scalarSmoothRound(input, params = {}) {
    const positions = input.positions;
    const morph = input.morph || null;
    const ids = input.ids;
    const cornerCount = positions.length / 3;
    const faceCount = cornerCount / 3;

    const representative = new Map();
    for (let c = 0; c < cornerCount; c++) {
        if (! representative.has(ids[c])) representative.set(ids[c], c);
    }
    const positionOf = (id, axis) => positions[representative.get(id) * 3 + axis];
    const morphOf = (id, axis) => morph[representative.get(id) * 3 + axis];

    // identity pair -> edge record
    const edges = new Map();
    const faceEdges = [];
    for (let f = 0; f < faceCount; f++) {
        const corners = [ f * 3, f * 3 + 1, f * 3 + 2 ];
        const faceIds = corners.map((c) => ids[c]);
        const list = [];
        for (let e = 0; e < 3; e++) {
            const a = faceIds[e];
            const b = faceIds[(e + 1) % 3];
            const ca = corners[e];
            const cb = corners[(e + 1) % 3];
            const key = a < b ? `${a}|${b}` : `${b}|${a}`;
            let record = edges.get(key);
            if (! record) {
                record = { key, lo: Math.min(a, b), hi: Math.max(a, b), faces: [] };
                edges.set(key, record);
            }
            record.faces.push({ face: f, a, b, ca, cb });
            list.push(record);
        }
        faceEdges.push(list);
    }

    const neighbors = new Map();
    const boundaryEdgeList = new Map();
    for (const record of edges.values()) {
        const link = (a, b) => {
            if (! neighbors.has(a)) neighbors.set(a, new Map());
            neighbors.get(a).set(b, representative.get(b));
            if (record.faces.length === 1) {
                if (! boundaryEdgeList.has(a)) boundaryEdgeList.set(a, []);
                boundaryEdgeList.get(a).push(record);
            }
        };
        link(record.lo, record.hi);
        link(record.hi, record.lo);
    }

    let nextId = Math.max(...ids);
    const edgeIdByKey = new Map();
    const edgeId = (record) => {
        if (! edgeIdByKey.has(record.key)) edgeIdByKey.set(record.key, ++nextId);
        return edgeIdByKey.get(record.key);
    };

    const blendIdentity = (id, refs, pick, axis) => {
        let value = 0;
        for (const [sourceId, weight] of refs) value += pick(sourceId, axis) * weight;
        return value;
    };

    const oldPositionRefs = new Map();
    for (const id of representative.keys()) {
        const boundary = boundaryEdgeList.get(id);
        let refs;
        if (boundary) {
            if (params.preserveEdges) {
                refs = [ [id, 1] ];
            } else {
                const n0 = boundary[0].lo === id ? boundary[0].hi : boundary[0].lo;
                const n1 = boundary[1].lo === id ? boundary[1].hi : boundary[1].lo;
                refs = [ [id, 0.75], [n0, 0.125], [n1, 0.125] ];
            }
        } else {
            const k = neighbors.get(id).size;
            const beta = (1 / k) * (0.625 - Math.pow(0.375 + 0.25 * Math.cos((2 * Math.PI) / k), 2));
            const heavy = (1 / k) / k;
            const w = (1 - (params.weight ?? 1)) * heavy + (params.weight ?? 1) * beta;
            refs = [ [id, 1 - w * k] ];
            for (const neighborId of neighbors.get(id).keys()) refs.push([neighborId, w]);
        }
        oldPositionRefs.set(id, refs);
    }

    const out = { positions: [], uv: [], ids: [], morph: morph ? [] : null };
    const uvSource = input.uv;

    for (let f = 0; f < faceCount; f++) {
        const corners = [ f * 3, f * 3 + 1, f * 3 + 2 ];
        const faceIds = corners.map((c) => ids[c]);

        // Standard 1-to-4 corner order matching the library output.
        const edgeCorner = (edgeIndex) => {
            const record = faceEdges[f][edgeIndex];
            const incidence = record.faces.find((inc) => inc.face === f);
            const lin = [ [incidence.ca, 0.5], [incidence.cb, 0.5] ];
            let positionRefs;
            if (record.faces.length === 1) {
                positionRefs = lin.map(([c, w]) => [ids[c], w]);
            } else {
                const other = record.faces.find((inc) => inc.face !== f);
                const opposite = (inc) => {
                    const used = new Set([inc.ca, inc.cb]);
                    for (let c = inc.face * 3; c < inc.face * 3 + 3; c++) if (! used.has(c)) return c;
                };
                positionRefs = [
                    [ids[incidence.ca], 0.375], [ids[incidence.cb], 0.375],
                    [ids[opposite(incidence)], 0.125], [ids[opposite(other)], 0.125],
                ];
            }
            return { id: edgeId(record), positionRefs, lin };
        };

        const m01 = edgeCorner(0);
        const m12 = edgeCorner(1);
        const m20 = edgeCorner(2);
        const specs = [
            { id: faceIds[0], old: true, lin: [ [corners[0], 1] ] }, m01, m20,
            { id: faceIds[1], old: true, lin: [ [corners[1], 1] ] }, m12, m01,
            { id: faceIds[2], old: true, lin: [ [corners[2], 1] ] }, m20, m12,
            m01, m12, m20,
        ];

        for (const spec of specs) {
            out.ids.push(spec.id);
            const positionRefs = spec.old
                ? oldPositionRefs.get(spec.id)
                : spec.positionRefs;
            for (let axis = 0; axis < 3; axis++) {
                out.positions.push(blendIdentity(spec.id, positionRefs, positionOf, axis));
                if (morph) out.morph.push(blendIdentity(spec.id, positionRefs, morphOf, axis));
            }
            for (let axis = 0; axis < 2; axis++) {
                let value = 0;
                for (const [corner, weight] of spec.lin) value += uvSource[corner * 2 + axis] * weight;
                out.uv.push(value);
            }
        }
    }

    return out;
}

// ---------------------------------------------------------------------------------------------
// Independent scalar reference for one topology aware flat round (1 triangle -> 4).
// ---------------------------------------------------------------------------------------------

function scalarFlatRound(input) {
    const positions = input.positions;
    const morph = input.morph || null;
    const uvSource = input.uv;
    const ids = input.ids;
    const faceCount = positions.length / 9;

    let nextId = Math.max(...ids);
    const edgeIdByKey = new Map();
    const edgeId = (a, b) => {
        const key = a < b ? `${a}|${b}` : `${b}|${a}`;
        if (! edgeIdByKey.has(key)) edgeIdByKey.set(key, ++nextId);
        return edgeIdByKey.get(key);
    };

    const out = { positions: [], uv: [], ids: [], morph: morph ? [] : null };
    const mid = (source, step, ca, cb, axis) => source[ca * step + axis] * 0.5 + source[cb * step + axis] * 0.5;

    for (let f = 0; f < faceCount; f++) {
        const c0 = f * 3, c1 = c0 + 1, c2 = c0 + 2;
        const id01 = edgeId(ids[c0], ids[c1]);
        const id12 = edgeId(ids[c1], ids[c2]);
        const id20 = edgeId(ids[c2], ids[c0]);
        const cornerIds = [ids[c0], id01, id20, ids[c1], id12, id01, ids[c2], id20, id12, id01, id12, id20];
        const sourceCorners = [c0, c0, c2, c1, c1, c0, c2, c2, c1, c0, c1, c2];
        const sourceCornersB = [c0, c1, c0, c1, c2, c1, c2, c0, c2, c1, c2, c0];
        for (let k = 0; k < 12; k++) {
            out.ids.push(cornerIds[k]);
            const ca = sourceCorners[k];
            const cb = sourceCornersB[k];
            const isOld = [0, 3, 6].includes(k);
            for (let axis = 0; axis < 3; axis++) {
                out.positions.push(isOld ? positions[ca * 3 + axis] : mid(positions, 3, ca, cb, axis));
                if (morph) out.morph.push(isOld ? morph[ca * 3 + axis] : mid(morph, 3, ca, cb, axis));
            }
            for (let axis = 0; axis < 2; axis++) {
                out.uv.push(isOld ? uvSource[ca * 2 + axis] : mid(uvSource, 2, ca, cb, axis));
            }
        }
    }
    return out;
}

// ---------------------------------------------------------------------------------------------
// identity group
// ---------------------------------------------------------------------------------------------

const identityCases = [

    {
        group: 'identity',
        name: 'coincident-components-never-connect',
        run(check) {
            // Two tetrahedron-like patches whose first vertex shares coordinates, distinct identities.
            const a = [0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0, 4];
            const b = [0, 0, 0, -3, 0, 0, 0, -5, 0, 0, 0, -7];
            const faces = [0, 2, 1, 0, 1, 3, 0, 3, 2, 1, 2, 3];
            const combined = buildGeometry({
                positions: [...a, ...b],
                index: [...faces, ...faces.map((i) => i + 4)],
                uv: [...a, ...b].flatMap((_, i) => (i % 3 === 0 ? [i / 3, 2 - i / 3] : [])),
            });
            // indexed input without ids: original indices are the identities
            const result = LoopSubdivision.smooth(combined, PARAMS);
            const separateA = LoopSubdivision.smooth(buildGeometry({
                positions: a, index: faces,
                uv: a.flatMap((_, i) => (i % 3 === 0 ? [i / 3, 2 - i / 3] : [])),
            }), PARAMS);

            check(result.index === null, 'result must stay non-indexed');
            // First component must subdivide exactly as if the touching component did not exist.
            near(check,
                arrayOf(result.attributes.position).slice(0, separateA.attributes.position.count * 3),
                arrayOf(separateA.attributes.position), EPS, 'component A positions');

            // Coincident input vertices keep distinct identities even though their input
            // coordinates are identical (they need not coincide after smoothing).
            near(check, a.slice(0, 3), b.slice(0, 3), EPS, 'input vertices coincide');
            const ids = result.userData.loopVertexIds;
            check(ids.length === result.attributes.position.count, 'id array length matches positions');
            check(ids[0] !== ids[separateA.attributes.position.count], 'coincident vertices keep distinct ids');
            // Both original identities survive independently.
            check(ids.includes(0) && ids.includes(4), 'both coincident component identities survive');

            // Every emitted id is a non-negative safe integer and new ids do not collide with old ids.
            const oldIdSet = new Set(combined.index.array);
            for (const id of ids) {
                check(Number.isSafeInteger(id) && id >= 0, `id ${id} must be a non-negative safe integer`);
            }
            const edgeIds = new Set(ids.filter((id) => ! oldIdSet.has(id)));
            check(edgeIds.size > 0, 'edge points received fresh identities');
        },
    },

    {
        group: 'identity',
        name: 'unrelated-edge-midpoints-coincide',
        run(check) {
            // Edge (0,1) midpoint and edge (4,5) midpoint both land on (1, 0, 0).
            const positions = [
                0, 0, 0, 2, 0, 0, 0, 2, 0,       // component A
                1, -1, 0, 1, 1, 0, 3, 1, 0,      // component B
            ];
            const ids = [0, 1, 2, 4, 5, 6];
            const geometry = buildGeometry({
                positions, ids,
                uv: [0, 0, 1, 0, 0, 1, 2, 2, 3, 2, 2, 3],
            });
            const result = LoopSubdivision.smooth(geometry, PARAMS);
            const flat = LoopSubdivision.flat(geometry, PARAMS);
            const outIds = result.userData.loopVertexIds;
            const flatPositions = arrayOf(flat.attributes.position);

            const coincidentCorners = [];
            for (let c = 0; c < outIds.length; c++) {
                const p = flatPositions.slice(c * 3, c * 3 + 3);
                if (p[0] === 1 && p[1] === 0 && p[2] === 0) coincidentCorners.push(c);
            }
            check(coincidentCorners.length >= 2, 'both midpoints appear in output');
            const distinctIds = new Set(coincidentCorners.map((c) => outIds[c]));
            check(distinctIds.size >= 2, 'unrelated edge midpoints keep distinct identities');
            const smoothPositions = arrayOf(result.attributes.position);
            for (let i = 1; i < coincidentCorners.length; i++) {
                near(check,
                    smoothPositions.slice(coincidentCorners[0] * 3, coincidentCorners[0] * 3 + 3),
                    smoothPositions.slice(coincidentCorners[i] * 3, coincidentCorners[i] * 3 + 3),
                    EPS, 'midpoint coordinates coincide');
            }
        },
    },

    {
        group: 'identity',
        name: 'edge-midpoint-hits-old-point',
        run(check) {
            // Component A edge midpoint (1,0,0) is an old control point of component B.
            const positions = [
                0, 0, 0, 2, 0, 0, 0, 2, 0,
                1, 0, 0, 1, 1, 0, 2, 1, 0,
            ];
            const ids = [0, 1, 2, 4, 5, 6];
            const geometry = buildGeometry({
                positions, ids,
                uv: [0, 0, 1, 0, 0, 1, 7, 7, 8, 7, 7, 8],
            });
            const flat = LoopSubdivision.flat(geometry, PARAMS);
            const result = LoopSubdivision.smooth(geometry, PARAMS);
            const outIds = result.userData.loopVertexIds;
            const flatPositions = arrayOf(flat.attributes.position);
            const cornersAtMidpoint = [];
            for (let c = 0; c < outIds.length; c++) {
                const p = flatPositions.slice(c * 3, c * 3 + 3);
                if (p[0] === 1 && p[1] === 0 && p[2] === 0) cornersAtMidpoint.push(c);
            }
            check(cornersAtMidpoint.length >= 2, 'edge point and old point both present');
            const idSet = new Set(cornersAtMidpoint.map((c) => outIds[c]));
            check(idSet.has(4) === false || idSet.size >= 2, 'old point and edge point do not merge');
            check(idSet.size >= 2, `expected separate identities, got ${[...idSet]}`);
            // The old point identity survives unchanged through the round.
            check(outIds.includes(4), 'old identity 4 survives');
        },
    },

    {
        group: 'identity',
        name: 'invalid-identity-data-throws-before-output',
        run(check) {
            const good = buildGeometry({
                positions: [0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, -1, 1, 0],
                uv: [0, 0, 1, 0, 0, 1, 5, 5, 5, 6, 4, 6],
                ids: [0, 1, 2, 0, 2, 3],
            });

            const nonIndexed = good.clone();
            delete nonIndexed.userData.loopVertexIds;
            let threw = false;
            try { LoopSubdivision.smooth(nonIndexed, PARAMS); } catch (error) { threw = true; }
            check(threw, 'non-indexed geometry without loopVertexIds must throw');

            const wrongLength = good.clone();
            wrongLength.userData.loopVertexIds = [0, 1, 2];
            check((() => { try { LoopSubdivision.smooth(wrongLength, PARAMS); return false; } catch { return true; } })(), 'bad length throws');

            const notInteger = good.clone();
            notInteger.userData.loopVertexIds = [0, 1, 2, 0, 2, 2.5];
            check((() => { try { LoopSubdivision.smooth(notInteger, PARAMS); return false; } catch { return true; } })(), 'non integer id throws');

            const negative = good.clone();
            negative.userData.loopVertexIds = [0, 1, 2, 0, 2, -1];
            check((() => { try { LoopSubdivision.smooth(negative, PARAMS); return false; } catch { return true; } })(), 'negative id throws');

            const inconsistentPosition = good.clone();
            inconsistentPosition.setAttribute('position', new Float32BufferAttribute(
                [0, 0, 0, 1, 0, 0, 0, 1, 0, 9, 9, 9, 0, 1, 0, -1, 1, 0], 3));
            check((() => { try { LoopSubdivision.smooth(inconsistentPosition, PARAMS); return false; } catch { return true; } })(),
                'same identity with different positions throws');

            const inconsistentMorph = buildGeometry({
                positions: [0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, -1, 1, 0],
                uv: [0, 0, 1, 0, 0, 1, 5, 5, 5, 6, 4, 6],
                ids: [0, 1, 2, 0, 2, 3],
                morph: [0, 0, 0, 1, 0, 0, 0, 1, 0, 5, 5, 5, 0, 1, 0, -1, 1, 0],
            });
            check((() => { try { LoopSubdivision.smooth(inconsistentMorph, PARAMS); return false; } catch { return true; } })(),
                'same identity with different morph values throws');

            let comboThrew = false;
            try { LoopSubdivision.smooth(good, { topologyAware: true, uvSmooth: true }); } catch { comboThrew = true; }
            check(comboThrew, 'topologyAware + uvSmooth must be rejected');
        },
    },
];

// ---------------------------------------------------------------------------------------------
// corners group
// ---------------------------------------------------------------------------------------------

const cornersCases = [

    {
        group: 'corners',
        name: 'scalar-one-round-positions-uv-and-morph',
        run(check) {
            // Closed tetrahedron: every old vertex is interior, every edge interior.
            const tetraPositions = [0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1];
            const tetraIndex = [0, 1, 2, 0, 3, 1, 0, 2, 3, 1, 3, 2];
            const tetra = buildGeometry({
                positions: tetraPositions,
                index: tetraIndex,
                uv: [0, 0, 1, 0, 0, 1, 1, 1],
                morph: tetraPositions.map((v, i) => 2 * v + [1, -2, 3][i % 3]),
            });
            const smooth = LoopSubdivision.smooth(tetra, { topologyAware: true, weight: 1 });
            const expanded = tetra.toNonIndexed();
            const expectedTetra = scalarSmoothRound({
                positions: arrayOf(expanded.attributes.position),
                uv: arrayOf(expanded.attributes.uv),
                ids: Array.from(tetra.index.array),
                morph: arrayOf(tetra.morphAttributes.position[0]).length
                    ? (() => {
                        const m = tetra.morphAttributes.position[0].array;
                        return Array.from(tetra.index.array).flatMap((vertexIndex) => [
                            m[vertexIndex * 3], m[vertexIndex * 3 + 1], m[vertexIndex * 3 + 2],
                        ]);
                    })()
                    : null,
            }, { weight: 1 });
            near(check, arrayOf(smooth.attributes.position), expectedTetra.positions, EPS, 'tetra positions');
            near(check, arrayOf(smooth.attributes.uv), expectedTetra.uv, EPS, 'tetra uv');
            near(check, arrayOf(smooth.morphAttributes.position[0]), expectedTetra.morph, EPS, 'tetra morph');

            // Boundary patch: single triangle, all edges are boundary.
            const patchPositions = [0, 0, 0, 2, 0, 0, 0, 2, 0];
            const patch = buildGeometry({
                positions: patchPositions,
                uv: [0, 0, 1, 0, 0, 1],
                ids: [0, 1, 2],
                morph: patchPositions.map((v, i) => v + [0.5, -0.5, 1][i % 3]),
            });
            const boundarySmooth = LoopSubdivision.smooth(patch, { topologyAware: true, weight: 1 });
            const expectedBoundary = scalarSmoothRound({
                positions: patchPositions,
                uv: [0, 0, 1, 0, 0, 1],
                ids: [0, 1, 2],
                morph: patchPositions.map((v, i) => v + [0.5, -0.5, 1][i % 3]),
            }, { weight: 1 });
            near(check, arrayOf(boundarySmooth.attributes.position), expectedBoundary.positions, EPS, 'boundary positions');
            near(check, arrayOf(boundarySmooth.attributes.uv), expectedBoundary.uv, EPS, 'boundary uv');
            near(check, arrayOf(boundarySmooth.morphAttributes.position[0]), expectedBoundary.morph, EPS, 'boundary morph');

            // Explicit boundary rule spot check: 3/4 own, 1/8 neighbors; edge point is midpoint.
            near(check, arrayOf(boundarySmooth.attributes.position).slice(0, 3), [0.25, 0.25, 0], EPS, 'boundary old point');
            near(check, arrayOf(boundarySmooth.attributes.position).slice(3, 6), [1, 0, 0], EPS, 'boundary edge midpoint');
        },
    },

    {
        group: 'corners',
        name: 'relative-morph-uses-base-cage-weights',
        run(check) {
            const positions = [0, 0, 0, 2, 0, 0, 0, 2, 0];
            const deltas = [0.1, 0, 0, 0, 0.2, 0, 0, 0, 0.3];
            const geometry = buildGeometry({
                positions, ids: [0, 1, 2],
                uv: [0, 0, 1, 0, 0, 1],
                morph: deltas, relative: true,
            });
            const result = LoopSubdivision.smooth(geometry, { topologyAware: true });
            // Feed the delta field through the same scalar rules by treating it as positions.
            const expected = scalarSmoothRound({
                positions: deltas, uv: [0, 0, 1, 0, 0, 1], ids: [0, 1, 2],
            }, { weight: 1 });
            near(check, arrayOf(result.morphAttributes.position[0]), expected.positions, EPS, 'relative morph deltas');
            check(result.morphTargetsRelative === true, 'relative flag is preserved');
        },
    },

    {
        group: 'corners',
        name: 'uv-seam-corners-share-geometry-keep-uv',
        run(check) {
            const geometry = buildGeometry({
                positions: [0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, -1, 1, 0],
                uv: [0, 0, 1, 0, 0, 1, 5, 5, 5, 6, 4, 6],
                ids: [0, 1, 2, 0, 2, 3],
                colors: [1, 0, 0, 0, 1, 0, 0, 0, 1, 0.2, 0.2, 0.2, 0.3, 0.3, 0.3, 0.4, 0.4, 0.4],
            });
            const result = LoopSubdivision.smooth(geometry, PARAMS);
            const ids = result.userData.loopVertexIds;
            const positions = arrayOf(result.attributes.position);
            const uv = arrayOf(result.attributes.uv);

            // The duplicated old vertex (identity 0) appears on both seam sides.
            const id0Corners = ids.map((id, corner) => (id === ids[0] ? corner : -1)).filter((c) => c >= 0);
            check(id0Corners.length >= 2, 'identity 0 survives on both sides of the seam');
            for (const corner of id0Corners) {
                near(check, positions.slice(corner * 3, corner * 3 + 3), positions.slice(0, 3), EPS, 'seam positions coincide');
            }
            const uvSets = new Set(id0Corners.map((corner) => uv.slice(corner * 2, corner * 2 + 2).join(',')));
            check(uvSets.size >= 2, 'seam corners keep their own face UVs');

            // Shared edge (identity pair 0,2) edge point: same geometry on both faces, different face UVs.
            check(ids[2] === ids[13], 'edge point identity is shared across the seam');
            near(check,
                positions.slice(2 * 3, 2 * 3 + 3),
                positions.slice(13 * 3, 13 * 3 + 3), EPS, 'edge point positions coincide');
            check(uv.slice(4, 6).join(',') !== uv.slice(26, 28).join(','), 'edge point UVs stay face linear per side');
            near(check, uv.slice(4, 6), [0, 0.5], EPS, 'face 0 edge uv');
            near(check, uv.slice(26, 28), [5, 5.5], EPS, 'face 1 edge uv');

            // Custom color attribute survives under the same name and length.
            check(!! result.attributes.color, 'color attribute is preserved');
            check(result.attributes.color.count === result.attributes.position.count, 'color count matches');
        },
    },

    {
        group: 'corners',
        name: 'flat-only-and-preserve-edges',
        run(check) {
            const geometry = buildGeometry({
                positions: [0, 0, 0, 2, 0, 0, 0, 2, 0],
                uv: [0, 0, 1, 0, 0, 1],
                ids: [0, 1, 2],
            });
            const flatOnly = LoopSubdivision.modify(geometry, 1, { topologyAware: true, flatOnly: true, split: false });
            near(check, arrayOf(flatOnly.attributes.position).slice(0, 3), [0, 0, 0], EPS, 'flatOnly keeps old point');
            near(check, arrayOf(flatOnly.attributes.position).slice(3, 6), [1, 0, 0], EPS, 'flatOnly edge midpoint');

            const preserved = LoopSubdivision.modify(geometry, 1, { topologyAware: true, preserveEdges: true, split: false });
            near(check, arrayOf(preserved.attributes.position).slice(0, 3), [0, 0, 0], EPS, 'preserveEdges fixes boundary old point');
            // Boundary edge points are still midpoints.
            near(check, arrayOf(preserved.attributes.position).slice(3, 6), [1, 0, 0], EPS, 'preserveEdges boundary edge midpoint');

            const flatDirect = LoopSubdivision.flat(geometry, PARAMS);
            near(check, arrayOf(flatDirect.attributes.position), arrayOf(flatOnly.attributes.position), EPS, 'flat entry matches flatOnly modify');
            check(flatDirect.userData.loopVertexIds.length === flatDirect.attributes.position.count, 'flat carries identities');
        },
    },

    {
        group: 'corners',
        name: 'presplit-groups-follow-subfaces-and-continue',
        run(check) {
            // Two coplanar triangles sharing edge identities (0,1,2) and (0,2,3).
            const geometry = buildGeometry({
                positions: [0, 0, 0, 2, 0, 0, 2, 2, 0, 0, 0, 0, 2, 2, 0, 0, 2, 0],
                uv: [0, 0, 1, 0, 1, 1, 0, 0, 1, 1, 0, 1],
                ids: [0, 1, 2, 0, 2, 3],
                groups: [
                    { start: 0, count: 3, materialIndex: 7 },
                    { start: 3, count: 3, materialIndex: 9 },
                ],
            });
            const split = LoopSubdivision.edgeSplit(geometry, { topologyAware: true });
            const splitIds = split.userData.loopVertexIds;
            check(split.index === null, 'presplit stays non-indexed');
            check(split.groups.length >= 2, 'both material groups survive presplit');
            check(split.groups[0].materialIndex === 7 && split.groups[1].materialIndex === 9, 'group order preserved');
            const covered = split.groups.reduce((sum, group) => sum + group.count, 0);
            check(covered === split.attributes.position.count, 'groups cover every sub face vertex');

            // Every sub face centroid must lie inside the original triangle of its material group.
            const pointInTriangle = (px, py, ax, ay, bx, by, cx, cy) => {
                const d1 = (px - bx) * (ay - by) - (ax - bx) * (py - by);
                const d2 = (px - cx) * (by - cy) - (bx - cx) * (py - cy);
                const d3 = (px - ax) * (cy - ay) - (cx - ax) * (py - ay);
                const hasNeg = d1 < 0 || d2 < 0 || d3 < 0;
                const hasPos = d1 > 0 || d2 > 0 || d3 > 0;
                return ! (hasNeg && hasPos);
            };
            const originals = [
                [[0, 0], [2, 0], [2, 2]],
                [[0, 0], [2, 2], [0, 2]],
            ];
            const splitPositions = arrayOf(split.attributes.position);
            let groupPointer = 0;
            for (let groupIndex = 0; groupIndex < split.groups.length; groupIndex++) {
                const group = split.groups[groupIndex];
                const tri = originals[group.materialIndex === 7 ? 0 : 1];
                for (let v = groupPointer; v < groupPointer + group.count; v += 3) {
                    const cx = (splitPositions[v * 3] + splitPositions[(v + 1) * 3] + splitPositions[(v + 2) * 3]) / 3;
                    const cy = (splitPositions[v * 3 + 1] + splitPositions[(v + 1) * 3 + 1] + splitPositions[(v + 2) * 3 + 1]) / 3;
                    check(pointInTriangle(cx, cy, tri[0][0], tri[0][1], tri[1][0], tri[1][1], tri[2][0], tri[2][1]),
                        `sub face stays inside original material ${group.materialIndex} face`);
                }
                groupPointer += group.count;
            }

            // Continue subdividing: identities travel on, groups scale with the actual sub faces.
            const continued = LoopSubdivision.modify(geometry, 2, { topologyAware: true });
            check(continued.groups.length >= 2, 'groups survive continued subdivision');
            check(continued.groups[0].materialIndex === 7, 'material order still preserved');
            const continuedCovered = continued.groups.reduce((sum, group) => sum + group.count, 0);
            check(continuedCovered === continued.attributes.position.count, 'continued groups cover all vertices');
            check(continued.userData.loopVertexIds.length === continued.attributes.position.count, 'continued ids length valid');
            check(new Set(splitIds).size > 0, 'presplit produced edge identities');

            // Two coplanar triangles that merely touch along coincident edges but use distinct
            // identities must not be treated as sharing an edge during presplit.
            const touching = buildGeometry({
                positions: [0, 0, 0, 2, 0, 0, 2, 2, 0, 0, 0, 0, 2, 2, 0, 0, 2, 0],
                uv: [0, 0, 1, 0, 1, 1, 0, 0, 1, 1, 0, 1],
                ids: [0, 1, 2, 10, 12, 11],
            });
            const touchingSplit = LoopSubdivision.edgeSplit(touching, { topologyAware: true });
            // No shared identity edges means no split triangles: exactly the original two faces.
            check(touchingSplit.attributes.position.count === touching.attributes.position.count,
                'touching disconnected components are not presplit together');
            const touchingContinued = LoopSubdivision.modify(touching, 1, { topologyAware: true });
            // Each isolated triangle still subdivides 1 -> 4 on its own.
            check(touchingContinued.attributes.position.count === touching.attributes.position.count * 4,
                'touching components still subdivide independently');
            const touchingIds = touchingContinued.userData.loopVertexIds;
            const half = touchingIds.length / 2;
            const idsA = new Set(touchingIds.slice(0, half));
            const idsB = new Set(touchingIds.slice(half));
            for (const id of idsA) check(! idsB.has(id), `touching component identities stay disjoint (${id})`);
        },
    },
];

// ---------------------------------------------------------------------------------------------
// continuation group
// ---------------------------------------------------------------------------------------------

const continuationCases = [

    {
        group: 'continuation',
        name: 'two-round-request-equals-chained-rounds',
        run(check) {
            const geometry = buildGeometry({
                positions: [0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, -1, 1, 0],
                uv: [0, 0, 1, 0, 0, 1, 5, 5, 5, 6, 4, 6],
                ids: [0, 1, 2, 0, 2, 3],
                colors: [1, 0, 0, 0, 1, 0, 0, 0, 1, 0.2, 0.2, 0.2, 0.3, 0.3, 0.3, 0.4, 0.4, 0.4],
                morph: [0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, -1, 1, 0],
            });

            for (const split of [false, true]) {
                const label = split ? 'split' : 'nosplit';
                const direct = LoopSubdivision.modify(geometry, 2, { topologyAware: true, split });
                const first = LoopSubdivision.modify(geometry, 1, { topologyAware: true, split });
                const chained = LoopSubdivision.modify(first, 1, { topologyAware: true, split });

                near(check, arrayOf(chained.attributes.position), arrayOf(direct.attributes.position), EPS, `${label} positions`);
                near(check, arrayOf(chained.attributes.uv), arrayOf(direct.attributes.uv), EPS, `${label} uv`);
                near(check, arrayOf(chained.attributes.color), arrayOf(direct.attributes.color), EPS, `${label} color`);
                near(check, arrayOf(chained.attributes.normal), arrayOf(direct.attributes.normal), EPS, `${label} normal`);
                near(check,
                    arrayOf(chained.morphAttributes.position[0]),
                    arrayOf(direct.morphAttributes.position[0]), EPS, `${label} morph`);
                check(JSON.stringify(chained.userData.loopVertexIds) === JSON.stringify(direct.userData.loopVertexIds),
                    `${label} identities match (deterministic numbering)`);
            }

            // flatOnly continuation must also be stable across chained calls.
            const flatDirect = LoopSubdivision.modify(geometry, 2, { topologyAware: true, flatOnly: true, split: false });
            const flatChained = LoopSubdivision.modify(
                LoopSubdivision.modify(geometry, 1, { topologyAware: true, flatOnly: true, split: false }),
                1, { topologyAware: true, flatOnly: true, split: false });
            near(check, arrayOf(flatChained.attributes.position), arrayOf(flatDirect.attributes.position), EPS, 'flatOnly continuation');
        },
    },

    {
        group: 'continuation',
        name: 'scalar-reference-multi-round',
        run(check) {
            // Independently recompute each round with the scalar reference and compare against modify(., 2).
            const positions = [0, 0, 0, 2, 0, 0, 0, 2, 0];
            const morph = positions.map((v, i) => 2 * v + [1, -2, 3][i % 3]);
            const geometry = buildGeometry({
                positions, ids: [0, 1, 2],
                uv: [0, 0, 1, 0, 0, 1],
                morph,
            });
            const round1 = scalarSmoothRound({ positions, uv: [0, 0, 1, 0, 0, 1], ids: [0, 1, 2], morph }, { weight: 1 });
            const round2 = scalarSmoothRound(round1, { weight: 1 });

            const result = LoopSubdivision.modify(geometry, 2, { topologyAware: true, split: false, weight: 1 });
            near(check, arrayOf(result.attributes.position), round2.positions, EPS, 'scalar round 2 positions');
            near(check, arrayOf(result.attributes.uv), round2.uv, EPS, 'scalar round 2 uv');
            near(check, arrayOf(result.morphAttributes.position[0]), round2.morph, EPS, 'scalar round 2 morph');
            check(JSON.stringify(result.userData.loopVertexIds) === JSON.stringify(round2.ids), 'scalar round 2 identities');
        },
    },

    {
        group: 'continuation',
        name: 'combined-vs-separate-components',
        run(check) {
            const a = [0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0, 4];
            const b = [0, 0, 0, -3, 0, 0, 0, -5, 0, 0, 0, -7];
            const faces = [0, 2, 1, 0, 1, 3, 0, 3, 2, 1, 2, 3];
            const uvFor = (points, offset = 0) => points.flatMap((_, i) => (i % 3 === 0 ? [i / 3 + offset, 2 - i / 3] : []));
            const morphFor = (points) => points.map((v, i) => 2 * v + [1, -2, 3][i % 3]);

            // Non-indexed combined cage with disjoint identity blocks.
            const expand = (points, index, idOffset) => {
                const positions = [];
                const uv = [];
                const ids = [];
                const baseUv = uvFor(points);
                for (const vertexIndex of index) {
                    positions.push(...points.slice(vertexIndex * 3, vertexIndex * 3 + 3));
                    uv.push(...baseUv.slice(vertexIndex * 2, vertexIndex * 2 + 2));
                    ids.push(vertexIndex + idOffset);
                }
                return { positions, uv, ids };
            };
            const partA = expand(a, faces, 0);
            const partB = expand(b, faces, 10);
            const combined = buildGeometry({
                positions: [...partA.positions, ...partB.positions],
                uv: [...partA.uv, ...partB.uv],
                ids: [...partA.ids, ...partB.ids],
                morph: [...morphFor(partA.positions), ...morphFor(partB.positions)],
            });
            const combinedResult = LoopSubdivision.modify(combined, 2, { topologyAware: true, split: false });

            const separateA = LoopSubdivision.modify(buildGeometry({
                positions: partA.positions, uv: partA.uv, ids: partA.ids, morph: morphFor(partA.positions),
            }), 2, { topologyAware: true, split: false });
            const separateB = LoopSubdivision.modify(buildGeometry({
                positions: partB.positions, uv: partB.uv, ids: partB.ids, morph: morphFor(partB.positions),
            }), 2, { topologyAware: true, split: false });

            const countA = separateA.attributes.position.count;
            const totalCount = combinedResult.attributes.position.count;
            check(totalCount === countA + separateB.attributes.position.count, 'triangle counts add up');

            // Full per-corner comparison, not just counts.
            near(check,
                arrayOf(combinedResult.attributes.position).slice(0, countA * 3),
                arrayOf(separateA.attributes.position), EPS, 'separate A positions');
            near(check,
                arrayOf(combinedResult.attributes.position).slice(countA * 3),
                arrayOf(separateB.attributes.position), EPS, 'separate B positions');
            near(check,
                arrayOf(combinedResult.attributes.uv).slice(0, countA * 2),
                arrayOf(separateA.attributes.uv), EPS, 'separate A uv');
            near(check,
                arrayOf(combinedResult.morphAttributes.position[0]).slice(countA * 3),
                arrayOf(separateB.morphAttributes.position[0]), EPS, 'separate B morph');

            // Identity equivalence allowing a consistent rename.
            const combinedIds = combinedResult.userData.loopVertexIds;
            const rename = new Map();
            const renamedA = [];
            for (let c = 0; c < countA; c++) {
                const sourceId = separateA.userData.loopVertexIds[c];
                if (! rename.has(sourceId)) rename.set(sourceId, combinedIds[c]);
                renamedA.push(rename.get(sourceId));
            }
            check(JSON.stringify(renamedA) === JSON.stringify(combinedIds.slice(0, countA)), 'A identities equivalent under rename');
            const renameB = new Map();
            const renamedB = [];
            for (let c = 0; c < separateB.attributes.position.count; c++) {
                const sourceId = separateB.userData.loopVertexIds[c];
                if (! renameB.has(sourceId)) renameB.set(sourceId, combinedIds[countA + c]);
                renamedB.push(renameB.get(sourceId));
            }
            check(JSON.stringify(renamedB) === JSON.stringify(combinedIds.slice(countA)), 'B identities equivalent under rename');
        },
    },

    {
        group: 'continuation',
        name: 'identity-travels-through-flat-and-smooth',
        run(check) {
            const geometry = buildGeometry({
                positions: [0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, -1, 1, 0],
                uv: [0, 0, 1, 0, 0, 1, 5, 5, 5, 6, 4, 6],
                ids: [0, 1, 2, 0, 2, 3],
            });
            const flat = LoopSubdivision.flat(geometry, PARAMS);
            check(Array.isArray(flat.userData.loopVertexIds), 'flat output carries identities');
            const scalarFlat = scalarFlatRound({
                positions: [0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, -1, 1, 0],
                uv: [0, 0, 1, 0, 0, 1, 5, 5, 5, 6, 4, 6],
                ids: [0, 1, 2, 0, 2, 3],
            });
            near(check, arrayOf(flat.attributes.position), scalarFlat.positions, EPS, 'scalar flat positions');
            near(check, arrayOf(flat.attributes.uv), scalarFlat.uv, EPS, 'scalar flat uv');
            check(JSON.stringify(flat.userData.loopVertexIds) === JSON.stringify(scalarFlat.ids), 'scalar flat identities');

            // A smooth round applied to the flat cage is one more subdivision level; verify it
            // against the independent scalar chain flat -> smooth rather than a single smooth.
            const smoothFromFlat = LoopSubdivision.smooth(flat, PARAMS);
            const scalarChain = scalarSmoothRound(scalarFlat, { weight: 1 });
            near(check, arrayOf(smoothFromFlat.attributes.position), scalarChain.positions, EPS, 'flat->smooth positions');
            near(check, arrayOf(smoothFromFlat.attributes.uv), scalarChain.uv, EPS, 'flat->smooth uv');
            check(JSON.stringify(smoothFromFlat.userData.loopVertexIds) === JSON.stringify(scalarChain.ids),
                'flat->smooth identities');

            // Presplit output is also a valid topology aware input.
            const split = LoopSubdivision.edgeSplit(geometry, { topologyAware: true });
            const splitSmooth = LoopSubdivision.smooth(split, PARAMS);
            check(splitSmooth.userData.loopVertexIds.length === splitSmooth.attributes.position.count, 'split->smooth ids length');
            check(splitSmooth.index === null, 'split->smooth stays non-indexed');

            // Original input is untouched.
            check(JSON.stringify(geometry.userData.loopVertexIds) === JSON.stringify([0, 1, 2, 0, 2, 3]), 'input ids unchanged');
            check(geometry.attributes.position.array.length === 18, 'input positions unchanged');

            // A geometry without normals must not gain one on the caller object.
            const noNormals = new BufferGeometry();
            noNormals.setAttribute('position', new Float32BufferAttribute(
                [0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, -1, 1, 0], 3));
            noNormals.setAttribute('uv', new Float32BufferAttribute([0, 0, 1, 0, 0, 1, 5, 5, 5, 6, 4, 6], 2));
            noNormals.userData.loopVertexIds = [0, 1, 2, 0, 2, 3];
            check(noNormals.attributes.normal === undefined, 'input starts without normals');
            const withNormals = LoopSubdivision.smooth(noNormals, PARAMS);
            check(noNormals.attributes.normal === undefined, 'caller geometry is not given a normal attribute');
            check(!! withNormals.attributes.normal, 'result geometry still gets normals');
        },
    },
];

export default [ ...identityCases, ...cornersCases, ...continuationCases ];
