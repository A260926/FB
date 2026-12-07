// Target checks for local InstancedMesh clipping.
//
// Every numeric expectation is produced by an independent, scalar reference
// implementation (row-major 4x4 algebra + a separately written convex polygon
// clipper). The assertions then go through the real Renderer / Program /
// Mesh / Geometry stack and inspect the recording device's actual draw calls
// and uploaded buffers - lastClipSubmission is only cross-checked, never
// trusted on its own.

import assert from 'node:assert/strict';
import { createDevice } from '../task_support/fixture.mjs';
import { Renderer } from '../src/core/Renderer.js';
import { Geometry } from '../src/core/Geometry.js';
import { Program } from '../src/core/Program.js';
import { Transform } from '../src/core/Transform.js';
import { Mesh } from '../src/core/Mesh.js';
import { Camera } from '../src/core/Camera.js';
import { Mat4 } from '../src/math/Mat4.js';
import { InstancedMesh } from '../src/extras/InstancedMesh.js';

const TOL = 1e-6;

// ---------------------------------------------------------------------------
// Independent scalar reference: row-major 4x4 matrices
// ---------------------------------------------------------------------------

function rmFromColMajor(m) {
    return [
        [m[0], m[4], m[8], m[12]],
        [m[1], m[5], m[9], m[13]],
        [m[2], m[6], m[10], m[14]],
        [m[3], m[7], m[11], m[15]],
    ];
}

function rmToColMajor(a) {
    return [
        a[0][0], a[1][0], a[2][0], a[3][0],
        a[0][1], a[1][1], a[2][1], a[3][1],
        a[0][2], a[1][2], a[2][2], a[3][2],
        a[0][3], a[1][3], a[2][3], a[3][3],
    ];
}

function rmMul(a, b) {
    const r = [[0, 0, 0, 0], [0, 0, 0, 0], [0, 0, 0, 0], [0, 0, 0, 0]];
    for (let i = 0; i < 4; i++)
        for (let j = 0; j < 4; j++)
            for (let k = 0; k < 4; k++) r[i][j] += a[i][k] * b[k][j];
    return r;
}

function rmInv(a) {
    const n = 4;
    const m = a.map((row) => row.slice());
    const inv = [[1, 0, 0, 0], [0, 1, 0, 0], [0, 0, 1, 0], [0, 0, 0, 1]];
    for (let col = 0; col < n; col++) {
        let pivot = col;
        for (let r = col + 1; r < n; r++) if (Math.abs(m[r][col]) > Math.abs(m[pivot][col])) pivot = r;
        assert.ok(Math.abs(m[pivot][col]) > 1e-12, 'reference: singular matrix');
        [m[pivot], m[col]] = [m[col], m[pivot]];
        [inv[pivot], inv[col]] = [inv[col], inv[pivot]];
        const d = m[col][col];
        for (let j = 0; j < n; j++) {
            m[col][j] /= d;
            inv[col][j] /= d;
        }
        for (let r = 0; r < n; r++) {
            if (r === col) continue;
            const f = m[r][col];
            for (let j = 0; j < n; j++) {
                m[r][j] -= f * m[col][j];
                inv[r][j] -= f * inv[col][j];
            }
        }
    }
    return inv;
}

function rmTranspose(a) {
    return [
        [a[0][0], a[1][0], a[2][0], a[3][0]],
        [a[0][1], a[1][1], a[2][1], a[3][1]],
        [a[0][2], a[1][2], a[2][2], a[3][2]],
        [a[0][3], a[1][3], a[2][3], a[3][3]],
    ];
}

function rmVec(a, v) {
    const out = [0, 0, 0, 0];
    for (let i = 0; i < 4; i++) for (let j = 0; j < 4; j++) out[i] += a[i][j] * v[j];
    return out;
}

// Reference: local plane [n, d] on a node with world matrix Wn, evaluated for
// an instance whose world matrix is Wi, expressed in geometry-local space.
function referencePlane(instanceWorld, nodeWorld, localPlane) {
    const toLocal = rmMul(rmInv(rmFromColMajor(nodeWorld)), rmFromColMajor(instanceWorld));
    return rmVec(rmTranspose(toLocal), localPlane);
}

function referenceSphere(positionData, vertexCount) {
    const min = [Infinity, Infinity, Infinity];
    const max = [-Infinity, -Infinity, -Infinity];
    for (let i = 0; i < vertexCount; i++) {
        for (let k = 0; k < 3; k++) {
            const v = positionData[i * 3 + k];
            min[k] = Math.min(min[k], v);
            max[k] = Math.max(max[k], v);
        }
    }
    const center = [(min[0] + max[0]) / 2, (min[1] + max[1]) / 2, (min[2] + max[2]) / 2];
    let radius = 0;
    for (let i = 0; i < vertexCount; i++) {
        let d2 = 0;
        for (let k = 0; k < 3; k++) d2 += (positionData[i * 3 + k] - center[k]) ** 2;
        radius = Math.max(radius, Math.sqrt(d2));
    }
    return { center, radius };
}

function planeEval(plane, p) {
    return plane[0] * p[0] + plane[1] * p[1] + plane[2] * p[2] + plane[3];
}

function refLerp(a, b, t) {
    return a + (b - a) * t;
}

// Independent convex polygon clipper (Sutherland-Hodgman), keeping d >= 0.
function referenceClipPolygon(poly, plane) {
    const out = [];
    for (let i = 0; i < poly.length; i++) {
        const cur = poly[i];
        const prev = poly[(i + poly.length - 1) % poly.length];
        const dc = planeEval(plane, cur.p);
        const dp = planeEval(plane, prev.p);
        const curIn = dc >= 0;
        const prevIn = dp >= 0;
        const cross = () => {
            const t = dp / (dp - dc);
            const v = { p: [0, 0, 0], w: [0, 0, 0], attrs: {} };
            for (let k = 0; k < 3; k++) {
                v.p[k] = refLerp(prev.p[k], cur.p[k], t);
                v.w[k] = refLerp(prev.w[k], cur.w[k], t);
            }
            for (const key in prev.attrs) {
                v.attrs[key] = prev.attrs[key].map((x, k) => refLerp(x, cur.attrs[key][k], t));
            }
            return v;
        };
        if (curIn) {
            if (!prevIn) out.push(cross());
            out.push(cur);
        } else if (prevIn) {
            out.push(cross());
        }
    }
    return out;
}

function areaSq(a, b, c) {
    const u = [b[0] - a[0], b[1] - a[1], b[2] - a[2]];
    const v = [c[0] - a[0], c[1] - a[1], c[2] - a[2]];
    const cx = u[1] * v[2] - u[2] * v[1];
    const cy = u[2] * v[0] - u[0] * v[2];
    const cz = u[0] * v[1] - u[1] * v[0];
    return cx * cx + cy * cy + cz * cz;
}

// Full reference submission for one mesh: { full, fragments, sliceVertices }.
function referenceSubmission(mesh, { camera = null } = {}) {
    const geometry = mesh.geometry;
    const position = geometry.attributes.position.data;
    const vertexCount = position.length / 3;
    const { center, radius } = referenceSphere(position, vertexCount);
    const indexAttr = geometry.attributes.index;
    const start = geometry.drawRange.start || 0;
    const triangleCount = geometry.drawRange.count / 3;

    const attrKeys = Object.keys(geometry.attributes).filter(
        (k) => k !== 'index' && !geometry.attributes[k].divisor
    );

    const full = [];
    const fragments = [];
    const sliceVertices = [];

    for (const transform of mesh.instanceTransforms) {
        let visible = true;
        const planeNodes = [];
        for (let node = transform; node; node = node.parent) {
            if (node.visible === false) visible = false;
            if (node.clipPlanes && node.clipPlanes.length) planeNodes.push(node);
        }
        if (!visible) continue;
        if (camera && !camera.frustumIntersectsMesh(mesh, transform.worldMatrix)) continue;

        const planes = [];
        for (const node of planeNodes)
            for (const local of node.clipPlanes)
                planes.push(referencePlane(transform.worldMatrix, node.worldMatrix, local));

        let fullyKept = planes.length > 0;
        let fullyOut = false;
        for (const plane of planes) {
            const nl = Math.hypot(plane[0], plane[1], plane[2]);
            const dot = plane[0] * center[0] + plane[1] * center[1] + plane[2] * center[2];
            const nearest = plane[3] + dot - radius * nl;
            const farthest = plane[3] + dot + radius * nl;
            if (farthest < -1e-12) {
                fullyOut = true;
                break;
            }
            if (nearest < -1e-12) fullyKept = false;
        }
        if (fullyOut) continue;
        if (fullyKept || !planes.length) {
            full.push(transform.index);
            continue;
        }

        for (let t = 0; t < triangleCount; t++) {
            const ids = [];
            for (let k = 0; k < 3; k++) {
                ids.push(indexAttr ? indexAttr.data[start + t * 3 + k] : start + t * 3 + k);
            }
            let poly = ids.map((id, k) => {
                const w = [0, 0, 0];
                w[k] = 1;
                const v = {
                    p: [position[id * 3], position[id * 3 + 1], position[id * 3 + 2]],
                    w,
                    attrs: {},
                };
                for (const key of attrKeys) {
                    if (key === 'position') continue;
                    const size = geometry.attributes[key].size;
                    v.attrs[key] = Array.from(geometry.attributes[key].data.slice(id * size, id * size + size));
                }
                return v;
            });

            for (const plane of planes) {
                poly = referenceClipPolygon(poly, plane);
                if (poly.length < 3) break;
            }
            if (poly.length < 3) continue;

            const sourceTriangle = Math.floor(start / 3) + t;
            for (let k = 1; k < poly.length - 1; k++) {
                const tri = [poly[0], poly[k], poly[k + 1]];
                if (!areaSq(tri[0].p, tri[1].p, tri[2].p)) continue;
                fragments.push({
                    instance: transform.index,
                    triangle: sourceTriangle,
                    weights: tri.map((v) => v.w.slice()),
                });
                for (const v of tri) sliceVertices.push(v);
            }
        }
    }
    return { full, fragments, sliceVertices };
}

// ---------------------------------------------------------------------------
// Shared scene builders
// ---------------------------------------------------------------------------

function makeProgram(gl, { lightmap = false } = {}) {
    const vertex = `attribute vec3 position; attribute vec3 normal; attribute vec2 uv; attribute vec4 color;
attribute mat4 instanceMatrix;${lightmap ? 'attribute vec4 lightmapScaleOffset;' : ''}
uniform mat4 projectionMatrix; uniform mat4 viewMatrix;
varying vec2 vUv; varying vec3 vNormal; varying vec4 vColor;
void main(){
  vUv = uv; vNormal = normal; vColor = color;
  gl_Position = projectionMatrix * viewMatrix * instanceMatrix * vec4(position, 1.0);
}`;
    const fragment = `precision highp float; varying vec2 vUv; varying vec3 vNormal; varying vec4 vColor;
void main(){ gl_FragColor = vColor + vec4(vNormal * 0.0, 0.0) + vec4(vUv * 0.0, 0.0); }`;
    return new Program(gl, { vertex, fragment, cullFace: false });
}

// Two triangles forming a quad in geometry-local space, stored as six
// non-indexed vertices (the same six work when an index is supplied).
function quadGeometry(gl, { matrices, indexed = false, lightmap = false } = {}) {
    const position = new Float32Array([
        -2, -1, 0, 2, -1, 0, 2, 1, 0,
        -2, -1, 0, 2, 1, 0, -2, 1, 0,
    ]);
    const normal = new Float32Array([
        0, 0, 1, 1, 0, 0, 0, 0, 1,
        0, 0, 1, 1, 0, 0, 1, 0, 0,
    ]);
    const uv = new Float32Array([
        0, 0, 1, 0, 1, 1,
        0, 0, 1, 1, 0, 1,
    ]);
    const color = new Float32Array([
        1, 0, 0, 1, 0, 1, 0, 1, 0, 0, 1, 1,
        1, 0, 0, 1, 0, 0, 1, 1, 1, 1, 0, 1,
    ]);
    const attributes = {
        position: { size: 3, data: position },
        normal: { size: 3, data: normal },
        uv: { size: 2, data: uv },
        color: { size: 4, data: color },
        instanceMatrix: { size: 16, instanced: 1, data: matrices },
    };
    if (indexed) {
        attributes.index = { data: new Uint16Array([0, 1, 2, 3, 4, 5]) };
    }
    if (lightmap) {
        const n = matrices.length / 16;
        const lm = new Float32Array(n * 4);
        for (let i = 0; i < n; i++) lm.set([i + 0.1, i + 0.2, i + 0.3, i + 0.4], i * 4);
        attributes.lightmapScaleOffset = { size: 4, instanced: 1, data: lm };
    }
    return new Geometry(gl, attributes);
}

function instanceMatrices(placements) {
    const data = new Float32Array(placements.length * 16);
    placements.forEach((p, i) => {
        const m = new Mat4();
        if (p.scale) {
            m[0] = p.scale[0];
            m[5] = p.scale[1];
            m[10] = p.scale[2];
        }
        m[12] = p.x ?? 0;
        m[13] = p.y ?? 0;
        m[14] = p.z ?? 0;
        m.toArray(data, i * 16);
    });
    return data;
}

function buildWorld({ placements = [{ x: -4, z: -5 }, { x: 0, z: -5 }, { x: 4, z: -5 }], indexed = false, lightmap = false } = {}) {
    const gl = createDevice();
    const renderer = new Renderer({ canvas: gl.canvas, width: 64, height: 64, autoClear: false });
    const matrices = instanceMatrices(placements);
    const geometry = quadGeometry(gl, { matrices, indexed, lightmap });
    const program = makeProgram(gl, { lightmap });
    const scene = new Transform();
    const mesh = new InstancedMesh(gl, { geometry, program });
    mesh.setParent(scene);
    const camera = new Camera(gl, { left: -10, right: 10, bottom: -10, top: 10, near: 0.1, far: 50 });
    mesh.addFrustumCull();
    return { gl, renderer, scene, mesh, geometry, program, camera };
}

function approxEqual(a, b, tol = TOL) {
    return Math.abs(a - b) <= tol * Math.max(1, Math.abs(a), Math.abs(b));
}

function assertVec(actual, expected, tol = TOL) {
    assert.equal(actual.length, expected.length);
    for (let i = 0; i < expected.length; i++) assert.ok(approxEqual(actual[i], expected[i], tol), `${actual[i]} !~ ${expected[i]}`);
}

function lastDraws(gl, before) {
    return gl.draws.slice(before);
}

// ---------------------------------------------------------------------------
// planes group: local plane math under TRS, non-uniform scale, mirror
// ---------------------------------------------------------------------------

const planesChecks = [
    {
        group: 'planes',
        name: 'plane-follows-nonuniform-scale-and-rotation',
        run(check) {
            const { gl, renderer, scene, mesh, camera } = buildWorld();
            const group = new Transform();
            group.setParent(scene);
            group.position.set(1, 0, 0);
            group.scale.set(2, 0.5, 3);
            group.rotation.y = Math.PI / 2;
            group.clipPlanes = [[1, 0, 0, 0.5]]; // keep local x >= -0.5
            mesh.instanceTransforms[1].setParent(group);
            mesh.enableClipping();
            renderer.render({ scene, camera, sort: false });

            const ref = referenceSubmission(mesh);
            check(ref.fragments.length > 0);
            check(mesh.lastClipSubmission.fragments.length === ref.fragments.length);
            const sliceDraw = gl.draws.find((d) => d.kind === 'arrays');
            check(!!sliceDraw);
            const refPositions = ref.sliceVertices.flatMap((v) => v.p);
            assertVec(sliceDraw.attributes.position.data, refPositions);
            check(true);
        },
    },
    {
        group: 'planes',
        name: 'mirrored-ancestor-flips-kept-side',
        run(check) {
            const { gl, renderer, scene, mesh, camera } = buildWorld();
            const group = new Transform();
            group.setParent(scene);
            group.scale.set(-1, 1, 1); // reflection: local +x is world -x
            group.clipPlanes = [[1, 0, 0, 0]]; // keep local +x => keep world -x
            mesh.instanceTransforms[1].setParent(group);
            mesh.enableClipping();
            renderer.render({ scene, camera, sort: false });

            const ref = referenceSubmission(mesh);
            check(ref.fragments.length > 0);
            const sliceDraw = gl.draws.find((d) => d.kind === 'arrays');
            assertVec(sliceDraw.attributes.position.data, ref.sliceVertices.flatMap((v) => v.p));
            // Geometry-local +x is mirrored to world -x: surviving points keep
            // geo x >= 0 but must land at world x <= 0 after the instance
            // world matrix (which is never applied a second time by drawing).
            const pos = sliceDraw.attributes.position.data;
            const wi = mesh.instanceTransforms[1].worldMatrix;
            for (let i = 0; i < pos.length; i += 3) {
                check(pos[i] >= -TOL);
                const worldX = wi[0] * pos[i] + wi[4] * pos[i + 1] + wi[8] * pos[i + 2] + wi[12];
                check(worldX <= TOL);
            }
            // The mirrored instance world matrix has a negative determinant.
            check(mesh.instanceTransforms[1].worldMatrix.determinant() < 0);
        },
    },
    {
        group: 'planes',
        name: 'multiple-planes-on-node-and-ancestor-intersect',
        run(check) {
            const { gl, renderer, scene, mesh, camera } = buildWorld();
            const outer = new Transform();
            outer.setParent(scene);
            outer.position.set(0.5, 0, 0);
            // local x >= 0; the plane rides along with outer's translation.
            outer.clipPlanes = [[1, 0, 0, 0]];
            const inner = new Transform();
            inner.setParent(outer);
            inner.position.set(0, 0, 0);
            // Two planes on the child node; untranslated they read directly in
            // geometry-local space: keep geo y within [-0.5, 0.5], cutting
            // both the bottom and top of the [-1, 1] quad.
            inner.clipPlanes = [
                [0, 1, 0, 0.5],
                [0, -1, 0, 0.5],
            ];
            mesh.instanceTransforms[1].setParent(inner);
            mesh.enableClipping();
            renderer.render({ scene, camera, sort: false });

            const ref = referenceSubmission(mesh);
            const sliceDraw = gl.draws.find((d) => d.kind === 'arrays');
            check(!!sliceDraw);
            assertVec(sliceDraw.attributes.position.data, ref.sliceVertices.flatMap((v) => v.p));
            const pos = sliceDraw.attributes.position.data;
            for (let i = 0; i < pos.length; i += 3) {
                // The instance inherits the outer node's translation, so that
                // node's plane stays relative to the moving frame: geo x >= 0.
                check(pos[i] >= -TOL);
                check(pos[i + 1] >= -0.5 - TOL); // inner node: geo y >= -0.5
                check(pos[i + 1] <= 0.5 + TOL); // inner node: geo y <= 0.5
            }
            check(true);
        },
    },
    {
        group: 'planes',
        name: 'ancestor-visibility-and-mesh-visibility',
        run(check) {
            const { gl, renderer, scene, mesh, camera } = buildWorld();
            const groupA = new Transform();
            groupA.setParent(scene);
            // Far planes: both grouped instances are fully kept, so hiding a
            // group is what actually removes its instance.
            groupA.clipPlanes = [[1, 0, 0, 10]];
            const groupB = new Transform();
            groupB.setParent(scene);
            groupB.clipPlanes = [[1, 0, 0, 10]];
            mesh.instanceTransforms[0].setParent(groupA);
            mesh.instanceTransforms[2].setParent(groupB);
            mesh.enableClipping();

            renderer.render({ scene, camera, sort: false });
            const visibleRef = referenceSubmission(mesh);
            check(visibleRef.full.length + visibleRef.fragments.length > 0);
            assert.deepEqual(mesh.lastClipSubmission.full, [0, 1, 2]);

            // Hiding one clip group removes only its own instance.
            groupA.visible = false;
            renderer.render({ scene, camera, sort: false });
            const ref = referenceSubmission(mesh);
            check(!mesh.lastClipSubmission.full.includes(0));
            check(!mesh.lastClipSubmission.fragments.some((f) => f.instance === 0));
            check(mesh.lastClipSubmission.full.includes(2) || mesh.lastClipSubmission.fragments.some((f) => f.instance === 2));
            assert.deepEqual(mesh.lastClipSubmission.full, ref.full);

            // Hiding a mesh ancestor skips the whole batch: no draw at all.
            const before = gl.draws.length;
            mesh.visible = false;
            renderer.render({ scene, camera, sort: false });
            check(gl.draws.length === before);
            mesh.visible = true;
            groupA.visible = true;
        },
    },
];

// ---------------------------------------------------------------------------
// fragments group: convex polygon clipping, interpolation, winding, range
// ---------------------------------------------------------------------------

const fragmentsChecks = [
    {
        group: 'fragments',
        name: 'crossing-triangle-interpolates-attributes-by-barycentric-weight',
        run(check) {
            const { gl, renderer, scene, mesh, camera } = buildWorld();
            const group = new Transform();
            group.setParent(scene);
            group.clipPlanes = [[1, 0, 0, -0.5]]; // geometry-local keep x >= 0.5
            mesh.instanceTransforms[1].setParent(group);
            mesh.enableClipping();
            renderer.render({ scene, camera, sort: false });

            const ref = referenceSubmission(mesh);
            check(ref.fragments.length >= 2); // cut triangle fans into pieces
            const sliceDraw = gl.draws.find((d) => d.kind === 'arrays');
            check(sliceDraw.count === ref.sliceVertices.length);

            // Positions, UV and color all match the scalar reference.
            const geometry = mesh.geometry;
            for (let i = 0; i < ref.sliceVertices.length; i++) {
                const rv = ref.sliceVertices[i];
                const base3 = i * 3;
                const base2 = i * 2;
                const base4 = i * 4;
                assertVec(sliceDraw.attributes.position.data.slice(base3, base3 + 3), rv.p);
                assertVec(sliceDraw.attributes.uv.data.slice(base2, base2 + 2), rv.attrs.uv);
                assertVec(sliceDraw.attributes.color.data.slice(base4, base4 + 4), rv.attrs.color);
            }

            // Independently rebuild every slice vertex's UV from the three
            // source triangle vertices and the recorded barycentric weights.
            // sliceVertices are emitted three per fragment, in fragment order.
            ref.fragments.forEach((frag, g) => {
                const start = geometry.drawRange.start || 0;
                const ids = [start + frag.triangle * 3, start + frag.triangle * 3 + 1, start + frag.triangle * 3 + 2];
                for (let corner = 0; corner < 3; corner++) {
                    const vertexIndex = g * 3 + corner;
                    const w = frag.weights[corner];
                    const rebuiltUV = [0, 0];
                    const rebuiltColor = [0, 0, 0, 0];
                    for (let k = 0; k < 3; k++) {
                        for (let c = 0; c < 2; c++) rebuiltUV[c] += w[k] * geometry.attributes.uv.data[ids[k] * 2 + c];
                        for (let c = 0; c < 4; c++) rebuiltColor[c] += w[k] * geometry.attributes.color.data[ids[k] * 4 + c];
                    }
                    const b2 = vertexIndex * 2;
                    const b4 = vertexIndex * 4;
                    assertVec(sliceDraw.attributes.uv.data.slice(b2, b2 + 2), rebuiltUV);
                    assertVec(sliceDraw.attributes.color.data.slice(b4, b4 + 4), rebuiltColor);
                }
            });

            // Interpolated normals are NOT renormalized at intersection points
            // (the two source normals differ, so midpoints are non-unit).
            const normals = sliceDraw.attributes.normal.data;
            const someNonUnit = Array.from({ length: normals.length / 3 }, (_, i) =>
                Math.abs(Math.hypot(normals[i * 3], normals[i * 3 + 1], normals[i * 3 + 2]) - 1)
            ).some((d) => d > 1e-4);
            check(someNonUnit);
        },
    },
    {
        group: 'fragments',
        name: 'winding-order-preserved-and-zero-area-dropped',
        run(check) {
            // Dedicated geometry: triangle 0 only touches the plane x=0 along
            // an edge (its apex is on the removed side), so its intersection
            // has zero area. Triangle 1 lies wholly on the kept side. Both are
            // authored CCW.
            const gl = createDevice();
            const renderer = new Renderer({ canvas: gl.canvas, width: 64, height: 64, autoClear: false });
            const matrices = instanceMatrices([{ x: 0, z: -5 }]);
            const geometry = new Geometry(gl, {
                position: { size: 3, data: new Float32Array([-1, 0, 0, 0, -1, 0, 0, 1, 0, 0, -1, 0, 1, 0, 0, 0, 1, 0]) },
                normal: { size: 3, data: new Float32Array([0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1]) },
                uv: { size: 2, data: new Float32Array([0, 0, 1, 0, 1, 1, 1, 0, 0, 1, 1, 1]) },
                color: { size: 4, data: new Float32Array(24).fill(0.5) },
                instanceMatrix: { size: 16, instanced: 1, data: matrices },
            });
            const program = makeProgram(gl);
            const scene = new Transform();
            const mesh = new InstancedMesh(gl, { geometry, program });
            mesh.setParent(scene);
            const camera = new Camera(gl, { left: -10, right: 10, bottom: -10, top: 10, near: 0.1, far: 50 });
            mesh.addFrustumCull();
            const group = new Transform();
            group.setParent(scene);
            group.clipPlanes = [[1, 0, 0, 0]]; // keep geo x >= 0
            mesh.instanceTransforms[0].setParent(group);
            mesh.enableClipping();
            renderer.render({ scene, camera, sort: false });

            const ref = referenceSubmission(mesh);
            const frags = mesh.lastClipSubmission.fragments;
            check(!frags.some((f) => f.triangle === 0)); // edge-only, zero area, dropped
            check(frags.some((f) => f.triangle === 1));

            const sliceDraw = gl.draws.find((d) => d.kind === 'arrays');
            const pos = sliceDraw.attributes.position.data;
            const signOf = (a, b, c) => {
                const ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2];
                const vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
                return uy * vz - uz * vy + (uz * vx - ux * vz) + (ux * vy - uy * vx);
            };
            // Source triangles are CCW; every emitted fan triangle keeps it.
            for (let i = 0; i < pos.length; i += 9) {
                const s = signOf(pos.slice(i, i + 3), pos.slice(i + 3, i + 6), pos.slice(i + 6, i + 9));
                check(s > 0);
            }
            assertVec(pos, ref.sliceVertices.flatMap((v) => v.p));
            // The surviving triangle is the uncut source triangle 1.
            assert.deepEqual(frags.map((f) => f.triangle), [1]);
            check(frags[0].weights.every((w) => w.some((x) => x === 1)));
        },
    },
    {
        group: 'fragments',
        name: 'fully-out-instance-submits-nothing',
        run(check) {
            const { gl, renderer, scene, mesh, camera } = buildWorld();
            const group = new Transform();
            group.setParent(scene);
            group.position.set(100, 0, 0); // plane far to the +x side in world
            group.clipPlanes = [[1, 0, 0, 0]];
            for (const t of mesh.instanceTransforms) t.setParent(group);
            mesh.enableClipping();
            const before = gl.draws.length;
            renderer.render({ scene, camera, sort: false });
            check(gl.draws.length === before); // no draw, not even an empty one
            check(mesh.lastClipSubmission.full.length === 0);
            check(mesh.lastClipSubmission.fragments.length === 0);
        },
    },
    {
        group: 'fragments',
        name: 'zero-instance-mesh-never-draws',
        run(check) {
            const gl = createDevice();
            const renderer = new Renderer({ canvas: gl.canvas, width: 64, height: 64, autoClear: false });
            const geometry = quadGeometry(gl, { matrices: new Float32Array(0) });
            const program = makeProgram(gl);
            const scene = new Transform();
            const mesh = new InstancedMesh(gl, { geometry, program });
            mesh.setParent(scene);
            const camera = new Camera(gl, { left: -10, right: 10, bottom: -10, top: 10, near: 0.1, far: 50 });
            mesh.addFrustumCull();
            mesh.enableClipping();
            const before = gl.draws.length;
            renderer.render({ scene, camera, sort: false });
            check(gl.draws.length === before);
            check(mesh.lastClipSubmission.full.length === 0);
        },
    },
    {
        group: 'fragments',
        name: 'indexed-geometry-respects-draw-range',
        run(check) {
            const { gl, renderer, scene, mesh, geometry, camera } = buildWorld({ indexed: true });
            geometry.setDrawRange(3, 3); // only the second triangle
            const group = new Transform();
            group.setParent(scene);
            group.clipPlanes = [[1, 0, 0, 0]];
            mesh.instanceTransforms[1].setParent(group);
            mesh.enableClipping();
            renderer.render({ scene, camera, sort: false });

            const ref = referenceSubmission(mesh);
            check(ref.fragments.every((f) => f.triangle === 1));
            const sliceDraw = gl.draws.find((d) => d.kind === 'arrays');
            assertVec(sliceDraw.attributes.position.data, ref.sliceVertices.flatMap((v) => v.p));

            // The full-batch instanced draw keeps the indexed path and the
            // caller's draw range.
            const fullDraw = gl.draws.find((d) => d.kind === 'elements-instanced');
            check(!!fullDraw);
            check(fullDraw.count === 3);
            check(!!fullDraw.index);
        },
    },
    {
        group: 'fragments',
        name: 'straddling-sphere-with-all-triangles-kept-is-still-correct',
        run(check) {
            const { gl, renderer, scene, mesh, camera } = buildWorld();
            const group = new Transform();
            group.setParent(scene);
            // Keep x >= -2.1: every vertex (x >= -2) survives, but the
            // bounding sphere radius ~2.236 crosses the plane, so this must
            // not be promoted to a whole-instance pass.
            group.clipPlanes = [[1, 0, 0, 2.1]];
            mesh.instanceTransforms[1].setParent(group);
            mesh.enableClipping();
            renderer.render({ scene, camera, sort: false });

            check(!mesh.lastClipSubmission.full.includes(1));
            const frags = mesh.lastClipSubmission.fragments.filter((f) => f.instance === 1);
            check(frags.length === 2);
            check(frags.every((f) => f.weights.every((w) => w.some((x) => x === 1))));
            const sliceDraw = gl.draws.find((d) => d.kind === 'arrays');
            const ref = referenceSubmission(mesh);
            assertVec(sliceDraw.attributes.position.data, ref.sliceVertices.flatMap((v) => v.p));
        },
    },
];

// ---------------------------------------------------------------------------
// submission group: real draws, uploaded buffers, cameras, lifecycle
// ---------------------------------------------------------------------------

const submissionChecks = [
    {
        group: 'submission',
        name: 'full-instances-stay-batched-in-source-order-with-world-matrices',
        run(check) {
            const { gl, renderer, scene, mesh, camera } = buildWorld();
            const group = new Transform();
            group.setParent(scene);
            group.clipPlanes = [[1, 0, 0, 0]];
            mesh.instanceTransforms[1].setParent(group); // only middle is cut
            mesh.enableClipping();
            renderer.render({ scene, camera, sort: false });

            const fullDraw = gl.draws.find((d) => d.kind === 'arrays-instanced');
            check(!!fullDraw);
            check(fullDraw.instances === 2);
            check(mesh.lastClipSubmission.full.length === 2);
            // Source order is preserved (0 before 2).
            assert.deepEqual(mesh.lastClipSubmission.full, [0, 2]);

            const uploaded = fullDraw.attributes.instanceMatrix.data;
            check(uploaded.length === 32);
            for (let i = 0; i < 2; i++) {
                const sourceIndex = mesh.lastClipSubmission.full[i];
                const expected = [];
                mesh.instanceTransforms[sourceIndex].worldMatrix.toArray(expected);
                assertVec(uploaded.slice(i * 16, i * 16 + 16), expected);
            }

            // The mesh world matrix is identity, but even with a non-identity
            // mesh matrix the uploaded instance matrix must not include it.
            mesh.position.set(7, 0, 0);
            renderer.render({ scene, camera, sort: false });
            const draw2 = gl.draws.find((d) => d.kind === 'arrays-instanced');
            for (let i = 0; i < 2; i++) {
                const sourceIndex = mesh.lastClipSubmission.full[i];
                const expected = [];
                mesh.instanceTransforms[sourceIndex].worldMatrix.toArray(expected);
                assertVec(draw2.attributes.instanceMatrix.data.slice(i * 16, i * 16 + 16), expected);
            }
        },
    },
    {
        group: 'submission',
        name: 'two-cameras-interleaved-rebuild-from-current-input',
        run(check) {
            const world = buildWorld();
            const { gl, renderer, scene, mesh, geometry, camera } = world;
            const group = new Transform();
            group.setParent(scene);
            group.clipPlanes = [[1, 0, 0, 0]];
            mesh.instanceTransforms[1].setParent(group);
            mesh.enableClipping();

            const cameraB = new Camera(gl, { left: -6, right: -2, bottom: -5, top: 5, near: 0.1, far: 50 });
            // No render has happened yet, so compute world matrices first.
            scene.updateMatrixWorld();
            camera.updateMatrixWorld();
            camera.updateFrustum();
            // Confirm independently that camera B rejects instance 2 (x=4).
            cameraB.updateMatrixWorld();
            cameraB.updateFrustum();
            check(!cameraB.frustumIntersectsMesh(mesh, mesh.instanceTransforms[2].worldMatrix));
            check(camera.frustumIntersectsMesh(mesh, mesh.instanceTransforms[2].worldMatrix));

            const snapshotFrom = (start) =>
                gl.draws.slice(start).map((d) => ({
                    kind: d.kind,
                    count: d.count,
                    instances: d.instances,
                    position: d.attributes.position ? [...d.attributes.position.data] : null,
                    matrix: d.attributes.instanceMatrix ? [...d.attributes.instanceMatrix.data] : null,
                }));

            const beforeA1 = gl.draws.length;
            renderer.render({ scene, camera, sort: false });
            const a1 = snapshotFrom(beforeA1);
            check(mesh.lastClipSubmission.full.includes(2) || mesh.lastClipSubmission.fragments.some((f) => f.instance === 2));

            const beforeB = gl.draws.length;
            renderer.render({ scene, camera: cameraB, sort: false });
            const bDraws = lastDraws(gl, beforeB);
            check(bDraws.length > 0);
            const allBIndices = new Set();
            mesh.lastClipSubmission.full.forEach((i) => allBIndices.add(i));
            mesh.lastClipSubmission.fragments.forEach((f) => allBIndices.add(f.instance));
            check(!allBIndices.has(2));

            const beforeA2 = gl.draws.length;
            renderer.render({ scene, camera, sort: false });
            const a2 = snapshotFrom(beforeA2);
            // A -> B -> A must reproduce A exactly; nothing compacted for B
            // leaks into the second A frame.
            assert.deepEqual(a2, a1);

            // Now edit the scene: move the clip plane, hide another group,
            // move an instance and edit source vertices, then render A again.
            // The output must follow the new inputs rather than cached slices.
            const hiddenGroup = new Transform();
            hiddenGroup.setParent(scene);
            mesh.instanceTransforms[0].setParent(hiddenGroup);
            hiddenGroup.visible = false;
            // Keep world x >= -1: instance 1 (span [-2, 2]) is still cut.
            group.position.set(-1, 0, 0);
            mesh.instanceTransforms[2].position.y = 6;
            for (let i = 1; i < geometry.attributes.position.data.length; i += 3)
                geometry.attributes.position.data[i] += 0.25;

            renderer.render({ scene, camera, sort: false });
            const after = mesh.lastClipSubmission;

            // The hidden group's instance is gone, and the reference built
            // from the current inputs matches the engine exactly.
            check(!after.full.includes(0) && !after.fragments.some((f) => f.instance === 0));
            const editedRef = referenceSubmission(mesh, { camera });
            assert.deepEqual(after.full, editedRef.full);
            assert.deepEqual(
                after.fragments.map((f) => `${f.instance}:${f.triangle}`),
                editedRef.fragments.map((f) => `${f.instance}:${f.triangle}`)
            );

            const sliceDraw = gl.draws.filter((d) => d.kind === 'arrays').at(-1);
            check(!!sliceDraw);
            assertVec(sliceDraw.attributes.position.data, editedRef.sliceVertices.flatMap((v) => v.p));
            // After the +0.25 edit every vertex y lies inside the edited
            // source range [-0.75, 1.25]; the pre-edit range was [-1, 1].
            const pos = sliceDraw.attributes.position.data;
            for (let i = 1; i < pos.length; i += 3) {
                check(pos[i] >= -0.75 - TOL && pos[i] <= 1.25 + TOL);
            }

            // The moved instance's fresh world matrix is what got uploaded.
            if (after.full.includes(2)) {
                const movedMatrix = [];
                mesh.instanceTransforms[2].worldMatrix.toArray(movedMatrix);
                const latestFull = gl.draws.filter((d) => d.kind === 'arrays-instanced').at(-1);
                const slot = after.full.indexOf(2);
                assertVec(latestFull.attributes.instanceMatrix.data.slice(slot * 16, slot * 16 + 16), movedMatrix);
            }
        },
    },
    {
        group: 'submission',
        name: 'lifecycle-disable-reenable-and-remove-release-resources',
        run(check) {
            const { gl, renderer, scene, mesh, geometry, camera } = buildWorld();
            const group = new Transform();
            group.setParent(scene);
            group.clipPlanes = [[1, 0, 0, 0]];
            mesh.instanceTransforms[1].setParent(group);

            const sourceBuffers = new Set(Object.values(geometry.attributes).map((a) => a.buffer?.id).filter(Boolean));
            mesh.enableClipping();
            mesh.enableClipping(); // idempotent: no duplicate engines / callbacks
            check(mesh.beforeRenderCallbacks.length === 0);
            renderer.render({ scene, camera, sort: false });
            const clippedDraws = gl.draws.length;
            check(clippedDraws > 0);

            mesh.disableClipping();
            check(mesh.clippingEnabled === false);
            check(mesh.lastClipSubmission === null);
            check(mesh.beforeRenderCallbacks.length === 1); // cull callback restored
            // Plain instanced path is back: one instanced draw, no slice draw.
            const before = gl.draws.length;
            renderer.render({ scene, camera, sort: false });
            const restored = lastDraws(gl, before);
            check(restored.every((d) => d.kind.includes('instanced')));
            check(!restored.some((d) => d.kind === 'arrays'));

            // Re-enable and confirm a single render still submits once only.
            mesh.enableClipping();
            const before2 = gl.draws.length;
            renderer.render({ scene, camera, sort: false });
            const again = lastDraws(gl, before2);
            check(again.length <= 2); // full batch + at most one slice draw
            check(mesh.beforeRenderCallbacks.length === 0);

            const engineBuffers = new Set(gl.draws.flatMap((d) =>
                Object.values(d.attributes).map((a) => a.buffer)
            ));
            mesh.removeFrustumCull();
            check(mesh.lastClipSubmission === null);
            check(mesh.clippingEnabled === false);
            // Every temporary buffer we created has been deleted...
            for (const id of engineBuffers) {
                if (sourceBuffers.has(id)) continue;
                check(gl.deletes.includes(id));
            }
            // ...and no caller-owned buffer was deleted.
            for (const id of sourceBuffers) check(!gl.deletes.includes(id));
        },
    },
    {
        group: 'submission',
        name: 'lightmap-attributes-compacted-and-carried-per-vertex',
        run(check) {
            const { gl, renderer, scene, mesh, camera } = buildWorld({ lightmap: true });
            const group = new Transform();
            group.setParent(scene);
            group.clipPlanes = [[1, 0, 0, 0]];
            mesh.instanceTransforms[1].setParent(group);
            mesh.enableClipping();
            renderer.render({ scene, camera, sort: false });

            const fullDraw = gl.draws.find((d) => d.kind === 'arrays-instanced');
            check(!!fullDraw.attributes.lightmapScaleOffset);
            check(fullDraw.attributes.lightmapScaleOffset.data.length === 2 * 4);
            const sliceDraw = gl.draws.find((d) => d.kind === 'arrays');
            check(!!sliceDraw.attributes.lightmapScaleOffset);
            check(sliceDraw.attributes.lightmapScaleOffset.data.length === sliceDraw.count * 4);
            // Slice vertices carry instance 1's lightmap vector.
            const lm1 = mesh.geometry.attributes.lightmapScaleOffset.data.slice(4, 8);
            for (let i = 0; i < sliceDraw.count; i++) {
                assertVec(sliceDraw.attributes.lightmapScaleOffset.data.slice(i * 4, i * 4 + 4), lm1);
            }
        },
    },
    {
        group: 'submission',
        name: 'source-geometry-is-never-mutated-by-clipping',
        run(check) {
            const { gl, renderer, scene, mesh, geometry, camera } = buildWorld({ indexed: true });
            const group = new Transform();
            group.setParent(scene);
            group.clipPlanes = [[1, 0, 0, 0]];
            mesh.instanceTransforms[1].setParent(group);
            mesh.enableClipping();

            const positionSnapshot = Float32Array.from(geometry.attributes.position.data);
            const uvSnapshot = Float32Array.from(geometry.attributes.uv.data);
            const drawRangeSnapshot = { ...geometry.drawRange };
            const instancedCountSnapshot = geometry.instancedCount;
            const attrKeys = Object.keys(geometry.attributes);

            for (let frame = 0; frame < 3; frame++) renderer.render({ scene, camera, sort: false });

            assert.deepEqual(Array.from(geometry.attributes.position.data), Array.from(positionSnapshot));
            assert.deepEqual(Array.from(geometry.attributes.uv.data), Array.from(uvSnapshot));
            assert.deepEqual(geometry.drawRange, drawRangeSnapshot);
            check(geometry.instancedCount === instancedCountSnapshot);
            assert.deepEqual(Object.keys(geometry.attributes), attrKeys);
            // Source index buffer identity is retained in the full batch.
            const fullDraw = gl.draws.find((d) => d.kind === 'elements-instanced');
            check(!!fullDraw);
            assert.deepEqual([...fullDraw.index], [0, 1, 2, 3, 4, 5]);
        },
    },
    {
        group: 'submission',
        name: 'ordinary-mesh-and-disabled-instance-path-unchanged',
        run(check) {
            const { gl, renderer, scene, mesh, camera } = buildWorld();
            // No enableClipping: original frustum-culled instanced path.
            const before = gl.draws.length;
            renderer.render({ scene, camera, sort: false });
            const draws = lastDraws(gl, before);
            check(draws.length === 1);
            check(draws[0].kind === 'arrays-instanced');
            check(draws[0].instances === 3);
            // A plain Mesh still draws through the normal path.
            const plainGeo = new Geometry(gl, { position: { size: 3, data: new Float32Array([0, 0, 0, 1, 0, 0, 0, 1, 0]) } });
            const plainProgram = new Program(gl, {
                vertex: `attribute vec3 position; uniform mat4 projectionMatrix; uniform mat4 viewMatrix; uniform mat4 modelMatrix;
void main(){ gl_Position = projectionMatrix * viewMatrix * modelMatrix * vec4(position, 1.0); }`,
                fragment: `precision highp float; void main(){ gl_FragColor = vec4(1.0); }`,
                cullFace: false,
            });
            const plain = new Mesh(gl, { geometry: plainGeo, program: plainProgram });
            plain.setParent(scene);
            const before2 = gl.draws.length;
            renderer.render({ scene, camera, sort: false });
            const plainDraws = lastDraws(gl, before2);
            check(plainDraws.some((d) => d.kind === 'arrays' && d.instances === 1));
        },
    },
];

export default [...planesChecks, ...fragmentsChecks, ...submissionChecks];
