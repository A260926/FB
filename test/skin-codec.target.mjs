// Target tests for the shared low-rank skin palette codec.
// Groups: metric (training/surface metric), projection (project() behavior),
// pipeline (Renderer/GLProgram/Scene integration).
//
// The numerical references below (per-vertex LBS, surface Gram, least
// squares) are implemented independently in this file and checked against
// the production codec through its public surface only.
//
// NOTE: the pipeline group runs the real Skeleton, Renderer, ProgramManager,
// Shader, GLProgram and Texture2D code paths, but the GL device in
// task_support/fixture.mjs only records calls. It does not compile or
// execute GLSL on a GPU, so nothing here (or in the numeric recomputation)
// is a verification of GPU execution.

import {
    Scene, Node, Mesh, Geometry, Material, Shader, Skeleton, Joint,
    Renderer, ProgramManager, library, rig, recorder
} from '../task_support/fixture.mjs';
import SkinPaletteCodec from '../src/SkinPaletteCodec.js';
import Texture from '../src/Texture.js';
import Texture2D from '../src/Texture2D.js';
import GLProgram from '../src/gpu/GLProgram.js';
import glenum from '../src/core/glenum.js';
import Matrix4 from '../src/math/Matrix4.js';

// ---------------------------------------------------------------------------
// Independent numerical references
// ---------------------------------------------------------------------------

// Legacy four-weight rule of clay.chunk.skin_matrix.
function refSlots(joint4, weight3) {
    const slots = [[joint4[0], weight3[0]]];
    if (weight3[1] > 1e-4) slots.push([joint4[1], weight3[1]]);
    if (weight3[2] > 1e-4) slots.push([joint4[2], weight3[2]]);
    const w3 = 1 - weight3[0] - weight3[1] - weight3[2];
    if (w3 > 1e-4) slots.push([joint4[3], w3]);
    return slots;
}

// Per-vertex linear blend skinning, L(P) as a flat xyz vector.
function refSurface(positions, joints, weights, palette) {
    const n = positions.length / 3;
    const out = new Float64Array(n * 3);
    for (let v = 0; v < n; v++) {
        const x = positions[v * 3];
        const y = positions[v * 3 + 1];
        const z = positions[v * 3 + 2];
        const slots = refSlots(
            [joints[v * 4], joints[v * 4 + 1], joints[v * 4 + 2], joints[v * 4 + 3]],
            [weights[v * 3], weights[v * 3 + 1], weights[v * 3 + 2]]
        );
        let ox = 0, oy = 0, oz = 0;
        for (const [j, w] of slots) {
            const o = j * 16;
            ox += w * (palette[o] * x + palette[o + 4] * y + palette[o + 8] * z + palette[o + 12]);
            oy += w * (palette[o + 1] * x + palette[o + 5] * y + palette[o + 9] * z + palette[o + 13]);
            oz += w * (palette[o + 2] * x + palette[o + 6] * y + palette[o + 10] * z + palette[o + 14]);
        }
        out[v * 3] = ox;
        out[v * 3 + 1] = oy;
        out[v * 3 + 2] = oz;
    }
    return out;
}

function refGram(vectors) {
    const n = vectors.length;
    const gram = [];
    for (let i = 0; i < n; i++) {
        gram[i] = new Float64Array(n);
        for (let j = 0; j < n; j++) {
            let dot = 0;
            const a = vectors[i], b = vectors[j];
            for (let k = 0; k < a.length; k++) dot += a[k] * b[k];
            gram[i][j] = dot;
        }
    }
    return gram;
}

// Independent symmetric eigensolver (cyclic Jacobi).
function refEigen(gram) {
    const n = gram.length;
    const a = gram.map(row => Float64Array.from(row));
    const vec = [];
    for (let i = 0; i < n; i++) {
        vec[i] = new Float64Array(n);
        vec[i][i] = 1;
    }
    for (let sweep = 0; sweep < 200; sweep++) {
        let off = 0;
        for (let p = 0; p < n; p++) for (let q = p + 1; q < n; q++) off += a[p][q] * a[p][q];
        if (off < 1e-30) break;
        for (let p = 0; p < n - 1; p++) {
            for (let q = p + 1; q < n; q++) {
                const apq = a[p][q];
                if (apq === 0) continue;
                const tau = (a[q][q] - a[p][p]) / (2 * apq);
                const t = (tau >= 0 ? 1 : -1) / (Math.abs(tau) + Math.sqrt(tau * tau + 1));
                const c = 1 / Math.sqrt(1 + t * t);
                const s = t * c;
                for (let k = 0; k < n; k++) {
                    const akp = a[k][p], akq = a[k][q];
                    a[k][p] = c * akp - s * akq;
                    a[k][q] = s * akp + c * akq;
                }
                for (let k = 0; k < n; k++) {
                    const apk = a[p][k], aqk = a[q][k];
                    a[p][k] = c * apk - s * aqk;
                    a[q][k] = s * apk + c * aqk;
                }
                for (let k = 0; k < n; k++) {
                    const vkp = vec[k][p], vkq = vec[k][q];
                    vec[k][p] = c * vkp - s * vkq;
                    vec[k][q] = s * vkp + c * vkq;
                }
            }
        }
    }
    const values = new Float64Array(n);
    const vectors = [];
    for (let k = 0; k < n; k++) {
        values[k] = a[k][k];
        const v = new Float64Array(n);
        for (let r = 0; r < n; r++) v[r] = vec[r][k];
        vectors.push(v);
    }
    return { values, vectors };
}

// Independent least squares: normal equations solved by Gaussian
// elimination with partial pivoting.
function refLstsq(basisColumns, target) {
    const r = basisColumns.length;
    if (r === 0) return new Float64Array(0);
    const rows = [];
    for (let i = 0; i < r; i++) {
        const row = new Float64Array(r + 1);
        for (let j = 0; j < r; j++) {
            let dot = 0;
            for (let k = 0; k < target.length; k++) dot += basisColumns[i][k] * basisColumns[j][k];
            row[j] = dot;
        }
        let dot = 0;
        for (let k = 0; k < target.length; k++) dot += basisColumns[i][k] * target[k];
        row[r] = dot;
        rows.push(row);
    }
    for (let col = 0; col < r; col++) {
        let pivot = col;
        for (let row = col + 1; row < r; row++) {
            if (Math.abs(rows[row][col]) > Math.abs(rows[pivot][col])) pivot = row;
        }
        const tmp = rows[col];
        rows[col] = rows[pivot];
        rows[pivot] = tmp;
        const d = rows[col][col];
        for (let row = 0; row < r; row++) {
            if (row === col) continue;
            const f = rows[row][col] / d;
            for (let k = col; k <= r; k++) rows[row][k] -= f * rows[col][k];
        }
    }
    const c = new Float64Array(r);
    for (let i = 0; i < r; i++) c[i] = rows[i][r] / rows[i][i];
    return c;
}

// Reference implementation of the documented projection for one prefix.
// Uses the quantized atlas (float32 values) and the input palette.
function refPrefixResult(geo, atlas, basisCount, rank, palette) {
    const J = geo.joints.length;
    const matrixSize = J * 16;
    const mean = atlas.subarray(0, matrixSize);
    const target = refSurface(geo.positions, geo.jointsAttr, geo.weights, palette);
    const surfaceMean = refSurface(geo.positions, geo.jointsAttr, geo.weights, mean);
    const b = new Float64Array(target.length);
    for (let i = 0; i < b.length; i++) b[i] = target[i] - surfaceMean[i];
    const basisSurfaces = [];
    for (let k = 0; k < rank; k++) {
        basisSurfaces.push(refSurface(
            geo.positions, geo.jointsAttr, geo.weights,
            atlas.subarray((k + 1) * matrixSize, (k + 2) * matrixSize)
        ));
    }
    const coeff64 = refLstsq(basisSurfaces, b);
    const coeff = Float32Array.from(coeff64);
    const recon = new Float64Array(matrixSize);
    for (let e = 0; e < matrixSize; e++) {
        let value = mean[e];
        for (let k = 0; k < rank; k++) value += coeff[k] * atlas[(k + 1) * matrixSize + e];
        recon[e] = value;
    }
    const approx = refSurface(geo.positions, geo.jointsAttr, geo.weights, recon);
    let error = 0;
    for (let v = 0; v < target.length; v += 3) {
        const dx = target[v] - approx[v];
        const dy = target[v + 1] - approx[v + 1];
        const dz = target[v + 2] - approx[v + 2];
        error = Math.max(error, Math.sqrt(dx * dx + dy * dy + dz * dz));
    }
    // S: largest per-vertex sum of absolute coordinate terms.
    const absMatrix = new Float64Array(matrixSize);
    for (let e = 0; e < matrixSize; e++) {
        let value = Math.abs(palette[e]) + Math.abs(mean[e]);
        for (let k = 0; k < rank; k++) value += Math.abs(coeff[k] * atlas[(k + 1) * matrixSize + e]);
        absMatrix[e] = value;
    }
    let maxTermSum = 0;
    const n = geo.positions.length / 3;
    for (let v = 0; v < n; v++) {
        const px = Math.abs(geo.positions[v * 3]);
        const py = Math.abs(geo.positions[v * 3 + 1]);
        const pz = Math.abs(geo.positions[v * 3 + 2]);
        const slots = refSlots(
            [geo.jointsAttr[v * 4], geo.jointsAttr[v * 4 + 1], geo.jointsAttr[v * 4 + 2], geo.jointsAttr[v * 4 + 3]],
            [geo.weights[v * 3], geo.weights[v * 3 + 1], geo.weights[v * 3 + 2]]
        );
        let termSum = 0;
        for (const [j, w] of slots) {
            const o = j * 16;
            for (let a = 0; a < 3; a++) {
                termSum += w * (
                    absMatrix[o + a] * px
                    + absMatrix[o + 4 + a] * py
                    + absMatrix[o + 8 + a] * pz
                    + absMatrix[o + 12 + a]
                );
            }
        }
        maxTermSum = Math.max(maxTermSum, termSum);
    }
    const errorBound = error + 64 * Math.pow(2, -23) * Math.max(1, maxTermSum);
    return { rank, coeff, recon, error, errorBound };
}

// ---------------------------------------------------------------------------
// Builders
// ---------------------------------------------------------------------------

function makeGeometryData({ positions, joints, weights, indices }) {
    const geometry = new Geometry();
    geometry.attributes.position.fromArray(positions);
    geometry.attributes.joint.fromArray(joints);
    geometry.attributes.weight.fromArray(weights);
    geometry.initIndicesFromArray(indices || [[0, 1, 2]]);
    geometry.updateBoundingBox();
    return geometry;
}

function makeRigEx({ positions, joints, weights, indices, bonePositions }) {
    const scene = new Scene();
    const root = new Node();
    scene.add(root);
    const bones = bonePositions.map(p => {
        const b = new Node();
        b.position.set(p[0], p[1], p[2]);
        root.add(b);
        return b;
    });
    scene.update();
    const geometry = makeGeometryData({ positions, joints, weights, indices });
    const skeleton = new Skeleton();
    skeleton.joints = bones.map((node, index) => new Joint({ name: 'joint' + index, node, index }));
    skeleton.updateJointMatrices();
    skeleton.updateJointsBoundingBoxes(geometry);
    skeleton.update();
    const material = new Material({ shader: library.get('clay.basic') });
    const mesh = new Mesh({
        geometry, material, skeleton,
        joints: bones.map((_, i) => i),
        frustumCulling: false
    });
    scene.add(mesh);
    const prepare = () => { scene.update(); skeleton.update(); };
    const palette = () => new Float32Array(skeleton.getSubSkinMatrices(mesh.__uid__, mesh.joints));
    const geoData = {
        positions: geometry.attributes.position.value,
        jointsAttr: geometry.attributes.joint.value,
        weights: geometry.attributes.weight.value,
        joints: mesh.joints
    };
    return { scene, root, bones, geometry, skeleton, material, mesh, prepare, palette, geoData };
}

function identityPalette(J) {
    const p = new Float32Array(J * 16);
    for (let j = 0; j < J; j++) {
        p[j * 16] = 1;
        p[j * 16 + 5] = 1;
        p[j * 16 + 10] = 1;
        p[j * 16 + 15] = 1;
    }
    return p;
}

function translationPalette(J, translations) {
    const p = identityPalette(J);
    translations.forEach((t, j) => {
        if (!t) return;
        p[j * 16 + 12] = t[0];
        p[j * 16 + 13] = t[1];
        p[j * 16 + 14] = t[2];
    });
    return p;
}

function mat4Identity() {
    return [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1];
}

function mat4Translation(x, y, z) {
    const m = mat4Identity();
    m[12] = x;
    m[13] = y;
    m[14] = z;
    return m;
}

function mat4RotationZ(angle) {
    const c = Math.cos(angle);
    const s = Math.sin(angle);
    const m = mat4Identity();
    m[0] = c;
    m[1] = s;
    m[4] = -s;
    m[5] = c;
    return m;
}

function mat4Mul(a, b) {
    const out = new Array(16).fill(0);
    for (let c = 0; c < 4; c++) {
        for (let r = 0; r < 4; r++) {
            let sum = 0;
            for (let k = 0; k < 4; k++) sum += a[k * 4 + r] * b[c * 4 + k];
            out[c * 4 + r] = sum;
        }
    }
    return out;
}

function mat4RotationZAbout(angle, pivot) {
    return mat4Mul(mat4Translation(pivot[0], pivot[1], pivot[2]),
        mat4Mul(mat4RotationZ(angle), mat4Translation(-pivot[0], -pivot[1], -pivot[2])));
}

function combinePalettes(J, boneMatrices) {
    const p = new Float32Array(J * 16);
    boneMatrices.forEach((m, j) => p.set(m, j * 16));
    return p;
}

function maxAbs(values) {
    let m = 0;
    for (let i = 0; i < values.length; i++) m = Math.max(m, Math.abs(values[i]));
    return m;
}

function expectRangeError(check, fn, label) {
    let thrown = null;
    try {
        fn();
    }
    catch (err) {
        thrown = err;
    }
    check(thrown instanceof RangeError, label + ' (got ' + (thrown && thrown.constructor.name) + ')');
}

function atlasRow(codec, row) {
    const matrixSize = codec.texture.width * 4;
    return codec.texture.pixels.subarray(row * matrixSize, (row + 1) * matrixSize);
}

// ---------------------------------------------------------------------------
// metric group
// ---------------------------------------------------------------------------

const metricSurfaceModes = {
    group: 'metric',
    name: 'surface gram selects mesh-visible modes, not matrix-element PCA',
    run(check) {
        const J = 2;
        const r = makeRigEx({
            positions: [[0, 0, 0], [10, 0, 0], [0, 10, 0]],
            joints: [[0, 0, 0, 0], [1, 1, 1, 1], [1, 1, 1, 1]],
            weights: [[1, 0, 0], [1, 0, 0], [1, 0, 0]],
            bonePositions: [[0, 0, 0], [0, 0, 0]]
        });
        // P1 rotates bone 0 by 90 degrees: a large matrix change that the
        // surface never sees (the only vertex on bone 0 sits at the origin).
        // P2 translates bone 1 by 0.1: a small matrix change the surface sees.
        const p0 = identityPalette(J);
        const p1 = combinePalettes(J, [mat4RotationZ(Math.PI / 2), mat4Identity()]);
        const p2 = combinePalettes(J, [mat4Identity(), mat4Translation(0.1, 0, 0)]);
        const palettes = [p0, p1, p2];
        const codec = new SkinPaletteCodec(r.mesh, palettes, 8);

        // Independent surface gram reference.
        const surfaces = palettes.map(p => refSurface(
            r.geoData.positions, r.geoData.jointsAttr, r.geoData.weights, p
        ));
        const meanSurface = new Float64Array(surfaces[0].length);
        for (const s of surfaces) for (let i = 0; i < meanSurface.length; i++) meanSurface[i] += s[i] / surfaces.length;
        const diffs = surfaces.map(s => s.map((v, i) => v - meanSurface[i]));
        const gram = refGram(diffs);
        const eigen = refEigen(gram);
        const order = [0, 1, 2].sort((a, b) => eigen.values[b] - eigen.values[a]);
        const lambdaMax = eigen.values[order[0]];
        check(Math.abs(lambdaMax - 0.0133333) < 1e-4, 'reference surface eigenvalue matches hand computation');
        check(eigen.values[order[1]] < 1e-12 * Math.max(1, lambdaMax), 'rotation mode has zero surface eigenvalue');
        check(codec.basisCount === 1, 'codec keeps only the mesh-visible mode');

        // The kept basis must be the translation on the surface: the vertex
        // on bone 0 does not move, the two vertices on bone 1 do. (The
        // matrix-space basis may still carry null-space rotation content,
        // which the surface never sees.)
        const basis = atlasRow(codec, 1);
        const basisSurface = refSurface(r.geoData.positions, r.geoData.jointsAttr, r.geoData.weights, basis);
        check(maxAbs(basisSurface.subarray(0, 3)) < 1e-6, 'basis does not move the bone-0 vertex on the surface');
        check(Math.abs(Math.abs(basisSurface[3]) - 0.7071) < 1e-3
            && Math.abs(Math.abs(basisSurface[6]) - 0.7071) < 1e-3,
            'basis surface is the unit bone-1 translation');
        check(Math.abs(basis[16 + 12]) > 0.05, 'basis carries the bone-1 translation');

        // Reference basis from the surface gram, sign aligned.
        const mean = new Float64Array(J * 16);
        for (const p of palettes) for (let e = 0; e < mean.length; e++) mean[e] += p[e] / palettes.length;
        const u = eigen.vectors[order[0]];
        const refBasis = new Float64Array(J * 16);
        for (let i = 0; i < palettes.length; i++) {
            const c = u[i] / Math.sqrt(lambdaMax);
            for (let e = 0; e < refBasis.length; e++) refBasis[e] += c * (palettes[i][e] - mean[e]);
        }
        let dot = 0;
        for (let e = 0; e < refBasis.length; e++) dot += refBasis[e] * basis[e];
        const sign = dot < 0 ? -1 : 1;
        let basisDiff = 0;
        for (let e = 0; e < refBasis.length; e++) basisDiff = Math.max(basisDiff, Math.abs(sign * refBasis[e] - basis[e]));
        check(basisDiff < 1e-5, 'atlas basis matches independent surface-gram basis');

        // Matrix-element PCA would pick the rotation instead: verify the
        // reference matrix-space top mode is dominated by bone 0, i.e. the
        // codec's choice is genuinely the opposite of matrix PCA.
        const matrixDiffs = palettes.map(p => p.map((v, e) => v - mean[e]));
        const matrixEigen = refEigen(refGram(matrixDiffs.map(d => Float64Array.from(d))));
        const mOrder = [0, 1, 2].sort((a, b) => matrixEigen.values[b] - matrixEigen.values[a]);
        const mu = matrixEigen.vectors[mOrder[0]];
        const matrixBasis = new Float64Array(J * 16);
        for (let i = 0; i < palettes.length; i++) {
            for (let e = 0; e < matrixBasis.length; e++) matrixBasis[e] += mu[i] * (palettes[i][e] - mean[e]);
        }
        check(maxAbs(matrixBasis.subarray(0, 16)) > 10 * maxAbs(matrixBasis.subarray(16, 32)),
            'matrix-element PCA is dominated by the invisible rotation');
    }
};

const metricRankDeficiency = {
    group: 'metric',
    name: 'rank deficiency and zero rank are legal training sets',
    run(check) {
        const r = makeRigEx({
            positions: [[1, 0, 0], [0, 1, 0], [0, 0, 1]],
            joints: [[0, 0, 0, 0], [1, 1, 1, 1], [1, 1, 1, 1]],
            weights: [[1, 0, 0], [1, 0, 0], [1, 0, 0]],
            bonePositions: [[0, 0, 0], [0, 0, 0]]
        });
        // Zero rank: all poses identical.
        const zeroCodec = new SkinPaletteCodec(r.mesh, [identityPalette(2), identityPalette(2), identityPalette(2)], 8);
        check(zeroCodec.basisCount === 0, 'identical poses give zero rank');
        check(zeroCodec.texture.height === 1, 'zero rank atlas has only the mean row');
        const rest = zeroCodec.project(identityPalette(2), 1e-3);
        check(rest.fallback === false && rest.rank === 0 && rest.coefficients.length === 0, 'zero rank codec still projects the mean');
        check(rest.error === 0 && rest.errorBound > 0, 'zero rank projection has exact error and positive bound');
        const moved = zeroCodec.project(translationPalette(2, [null, [0.5, 0, 0]]), 1e-3);
        check(moved.fallback === true && moved.rank === -1, 'zero rank codec falls back outside the mean');

        // Rank deficiency: 4 poses spanning only 2 surface directions.
        const plane = [
            translationPalette(2, [null, [0, 0, 0]]),
            translationPalette(2, [null, [1, 0, 0]]),
            translationPalette(2, [null, [0, 1, 0]]),
            translationPalette(2, [null, [1, 1, 0]])
        ];
        const planeCodec = new SkinPaletteCodec(r.mesh, plane, 8);
        check(planeCodec.basisCount === 2, 'coplanar poses give rank 2, not frames-1');
        check(planeCodec.texture.height === 3, 'atlas height matches basis count');
        const inPlane = planeCodec.project(translationPalette(2, [null, [0.25, 0.75, 0]]), 1e-3);
        check(inPlane.fallback === false && inPlane.rank === 2, 'in-plane pose projects with full rank');
        check(inPlane.errorBound <= 1e-3, 'in-plane projection stays inside the error bound');
    }
};

const metricInverseBind = {
    group: 'metric',
    name: 'non-identity inverse bind and multi-bone blending',
    run(check) {
        const r = makeRigEx({
            positions: [[1.2, 0.1, 0], [0.1, 1.8, 0], [1.1, 2.1, 0.2]],
            joints: [[0, 1, 0, 1], [1, 0, 0, 1], [0, 1, 1, 0]],
            weights: [[0.6, 0, 0], [0.5, 0, 0], [0.3, 0.3, 0]],
            bonePositions: [[1, 0, 0], [0, 2, 0]]
        });
        // Poses from the real skeleton: rotation about the bone pivot and
        // translations, so inverse bind matrices are non-identity.
        const palettes = [];
        const poses = [
            () => {},
            () => { r.bones[0].rotation.set(0, 0, Math.sin(0.2), Math.cos(0.2)); },
            () => { r.bones[1].position.set(0.5, 2.25, -0.3); },
            () => {
                r.bones[0].rotation.set(0, 0, Math.sin(0.2), Math.cos(0.2));
                r.bones[0].position.set(1.1, 0.2, 0.1);
                r.bones[1].position.set(0.5, 2.25, -0.3);
            }
        ];
        for (const pose of poses) {
            r.bones[0].position.set(1, 0, 0);
            r.bones[0].rotation.set(0, 0, 0, 1);
            r.bones[1].position.set(0, 2, 0);
            r.bones[1].rotation.set(0, 0, 0, 1);
            pose();
            r.prepare();
            palettes.push(r.palette());
        }
        const codec = new SkinPaletteCodec(r.mesh, palettes, 8);

        // Mean row is the exact float32 quantization of the double mean.
        const mean = new Float64Array(32);
        for (const p of palettes) for (let e = 0; e < 32; e++) mean[e] += p[e] / palettes.length;
        const meanRow = atlasRow(codec, 0);
        let meanExact = true;
        for (let e = 0; e < 32; e++) meanExact = meanExact && meanRow[e] === Math.fround(mean[e]);
        check(meanExact, 'atlas mean row is the float32 quantized double mean');

        // Reference surface gram says all three centered modes survive.
        const surfaces = palettes.map(p => refSurface(
            r.geoData.positions, r.geoData.jointsAttr, r.geoData.weights, p
        ));
        const meanSurface = new Float64Array(surfaces[0].length);
        for (const s of surfaces) for (let i = 0; i < meanSurface.length; i++) meanSurface[i] += s[i] / surfaces.length;
        const diffs = surfaces.map(s => s.map((v, i) => v - meanSurface[i]));
        const eigen = refEigen(refGram(diffs));
        const sorted = Float64Array.from(eigen.values).sort((a, b) => b - a);
        const kept = sorted.filter(l => l > 1e-12 * Math.max(1, sorted[0])).length;
        check(codec.basisCount === Math.min(3, kept), 'basis count matches independent surface gram');
        check(codec.basisCount === 3, 'all three pose directions are surface visible');

        // The quantized basis rows are orthonormal on the surface.
        const basisSurfaces = [];
        for (let k = 0; k < codec.basisCount; k++) {
            basisSurfaces.push(refSurface(
                r.geoData.positions, r.geoData.jointsAttr, r.geoData.weights, atlasRow(codec, k + 1)
            ));
        }
        const basisGram = refGram(basisSurfaces);
        for (let i = 0; i < codec.basisCount; i++) {
            for (let j = 0; j < codec.basisCount; j++) {
                const expected = i === j ? 1 : 0;
                check(Math.abs(basisGram[i][j] - expected) < 1e-4,
                    'surface basis is orthonormal after quantization (' + i + ',' + j + ')');
            }
        }
    }
};

const metricKeepThreshold = {
    group: 'metric',
    name: 'eigenvalue keep threshold 1e-12 * max(1, lambdaMax)',
    run(check) {
        const r = makeRigEx({
            positions: [[1, 0, 0], [1, 0, 0], [0, 0, 1]],
            joints: [[0, 0, 0, 0], [1, 1, 1, 1], [0, 0, 0, 0]],
            weights: [[1, 0, 0], [1, 0, 0], [1, 0, 0]],
            bonePositions: [[0, 0, 0], [0, 0, 0]]
        });
        const cases = [
            { T: 100, eps: 1e-2, expected: 2 },
            { T: 100, eps: 1e-5, expected: 1 },
            { T: 1e-3, eps: 1e-8, expected: 1 },
            { T: 1e-3, eps: 1e-5, expected: 2 }
        ];
        for (const c of cases) {
            const palettes = [
                translationPalette(2, [[0, 0, 0], [0, 0, 0]]),
                translationPalette(2, [[c.T, 0, 0], [0, 0, 0]]),
                translationPalette(2, [[c.T, 0, 0], [c.eps, 0, 0]])
            ];
            const codec = new SkinPaletteCodec(r.mesh, palettes, 8);
            // Independent reference count under the documented threshold.
            const surfaces = palettes.map(p => refSurface(
                r.geoData.positions, r.geoData.jointsAttr, r.geoData.weights, p
            ));
            const meanSurface = new Float64Array(surfaces[0].length);
            for (const s of surfaces) for (let i = 0; i < meanSurface.length; i++) meanSurface[i] += s[i] / surfaces.length;
            const diffs = surfaces.map(s => s.map((v, i) => v - meanSurface[i]));
            const eigen = refEigen(refGram(diffs));
            const sorted = Float64Array.from(eigen.values).sort((a, b) => b - a);
            const threshold = 1e-12 * Math.max(1, sorted[0]);
            const refCount = sorted.filter(l => l > threshold).length;
            check(codec.basisCount === Math.min(2, refCount),
                'basis count matches reference threshold for T=' + c.T + ' eps=' + c.eps);
            check(codec.basisCount === c.expected,
                'threshold case T=' + c.T + ' eps=' + c.eps + ' keeps ' + c.expected);
            check(codec.texture.height === 1 + codec.basisCount, 'atlas height tracks basis count');
        }
        // The max(1, lambdaMax) clamp is exercised: the small-T cases have
        // lambdaMax < 1, so the absolute floor 1e-12 decides.
        const small = new SkinPaletteCodec(r.mesh, [
            translationPalette(2, [[0, 0, 0], [0, 0, 0]]),
            translationPalette(2, [[1e-3, 0, 0], [0, 0, 0]]),
            translationPalette(2, [[1e-3, 0, 0], [1e-8, 0, 0]])
        ], 8);
        check(small.basisCount === 1, 'absolute 1e-12 floor drops the tiny second mode');
    }
};

const metricAtlasAndValidation = {
    group: 'metric',
    name: 'atlas layout, read-only surface, input independence and RangeError validation',
    run(check) {
        const r = makeRigEx({
            positions: [[0, 0, 0], [1, 0, 0], [0, 1, 0]],
            joints: [[0, 1, 0, 1], [0, 1, 0, 1], [0, 1, 0, 1]],
            weights: [[0.75, 0, 0], [0.25, 0, 0], [0.5, 0, 0]],
            bonePositions: [[0, 0, 0], [0, 0, 0]]
        });
        const p0 = r.palette();
        r.bones[1].position.x = 2;
        r.prepare();
        const p1 = r.palette();
        const codec = new SkinPaletteCodec(r.mesh, [p0, p1], 1);

        check(codec.basisCount === 1, 'basis count of two-pose codec');
        check(codec.texture instanceof Texture2D, 'texture is a real Texture2D');
        check(codec.texture.width === 8 && codec.texture.height === 2, 'atlas dimensions 4J x (1 + basisCount)');
        check(codec.texture.pixels instanceof Float32Array && codec.texture.pixels.length === 64, 'atlas pixels');
        check(codec.texture.type === Texture.FLOAT, 'atlas is FLOAT');
        check(codec.texture.minFilter === Texture.NEAREST && codec.texture.magFilter === Texture.NEAREST, 'atlas is NEAREST');
        check(codec.texture.useMipmap === false, 'atlas has no mipmap');
        check(Object.getOwnPropertyDescriptor(SkinPaletteCodec.prototype, 'basisCount').set === undefined
            && Object.getOwnPropertyDescriptor(SkinPaletteCodec.prototype, 'texture').set === undefined,
            'basisCount and texture are read-only');

        // Input independence: mutating the training arrays and the geometry
        // after construction must not change the codec.
        const atlasSnapshot = Float32Array.from(codec.texture.pixels);
        const before = codec.project(p1, 1e-3);
        p0.fill(9);
        p1.fill(9);
        r.geometry.attributes.position.value.fill(7);
        let independent = true;
        for (let i = 0; i < atlasSnapshot.length; i++) independent = independent && codec.texture.pixels[i] === atlasSnapshot[i];
        check(independent, 'codec copies the training palettes');
        const after = codec.project(r.palette(), 1e-3);
        check(after.rank === before.rank && after.coefficients[0] === before.coefficients[0]
            && after.palette[28] === before.palette[28],
            'later mutation of inputs does not change projections');
        r.geometry.attributes.position.fromArray([[0, 0, 0], [1, 0, 0], [0, 1, 0]]);

        // Validation battery.
        const good = () => [identityPalette(2), translationPalette(2, [null, [1, 0, 0]])];
        expectRangeError(check, () => new SkinPaletteCodec(r.mesh, [], 1), 'zero palettes rejected');
        expectRangeError(check, () => new SkinPaletteCodec(r.mesh, [identityPalette(2)], 1), 'one palette rejected');
        expectRangeError(check, () => new SkinPaletteCodec(r.mesh,
            Array.from({ length: 33 }, () => identityPalette(2)), 1), '33 palettes rejected');
        const shared = identityPalette(2);
        expectRangeError(check, () => new SkinPaletteCodec(r.mesh, [shared, shared], 1), 'shared palette arrays rejected');
        expectRangeError(check, () => new SkinPaletteCodec(r.mesh, [identityPalette(2), new Float32Array(10)], 1), 'wrong palette length rejected');
        expectRangeError(check, () => new SkinPaletteCodec(r.mesh, [identityPalette(2), [1, 0, 0]], 1), 'non Float32Array palette rejected');
        const nanPalette = identityPalette(2);
        nanPalette[5] = NaN;
        expectRangeError(check, () => new SkinPaletteCodec(r.mesh, [identityPalette(2), nanPalette], 1), 'NaN palette rejected');
        const hugePalette = translationPalette(2, [null, [10001, 0, 0]]);
        expectRangeError(check, () => new SkinPaletteCodec(r.mesh, [identityPalette(2), hugePalette], 1), 'component above 1e4 rejected');
        const skewPalette = identityPalette(2);
        skewPalette[15] = 0.5;
        expectRangeError(check, () => new SkinPaletteCodec(r.mesh, [identityPalette(2), skewPalette], 1), 'non affine palette rejected');
        expectRangeError(check, () => new SkinPaletteCodec(r.mesh, good(), 0), 'maxRank 0 rejected');
        expectRangeError(check, () => new SkinPaletteCodec(r.mesh, good(), 9), 'maxRank 9 rejected');
        expectRangeError(check, () => new SkinPaletteCodec(r.mesh, good(), 1.5), 'fractional maxRank rejected');
        expectRangeError(check, () => new SkinPaletteCodec(r.mesh, good(), NaN), 'NaN maxRank rejected');
        expectRangeError(check, () => new SkinPaletteCodec(new Mesh({ geometry: r.geometry, material: r.material }), good(), 1),
            'mesh without skeleton rejected');

        const badJointsMesh = new Mesh({ geometry: r.geometry, material: r.material, skeleton: r.skeleton, joints: [0, 5] });
        expectRangeError(check, () => new SkinPaletteCodec(badJointsMesh, good(), 1), 'joint mapping out of range rejected');
        const halfJointMesh = new Mesh({ geometry: r.geometry, material: r.material, skeleton: r.skeleton, joints: [0, 0.5] });
        expectRangeError(check, () => new SkinPaletteCodec(halfJointMesh, good(), 1), 'fractional joint mapping rejected');

        const instancedMesh = new Mesh({ geometry: r.geometry, material: r.material, skeleton: r.skeleton, joints: [0, 1] });
        instancedMesh.isInstancedMesh = () => true;
        expectRangeError(check, () => new SkinPaletteCodec(instancedMesh, good(), 1), 'instanced mesh rejected');
        const offsetMesh = new Mesh({ geometry: r.geometry, material: r.material, skeleton: r.skeleton, joints: [0, 1] });
        offsetMesh.offsetMatrix = new Matrix4();
        expectRangeError(check, () => new SkinPaletteCodec(offsetMesh, good(), 1), 'offsetMatrix rejected');
        const morphMesh = new Mesh({ geometry: r.geometry, material: r.material, skeleton: r.skeleton, joints: [0, 1] });
        morphMesh.morphWeights = [0.5];
        expectRangeError(check, () => new SkinPaletteCodec(morphMesh, good(), 1), 'morph targets rejected');
        const linesMesh = new Mesh({ geometry: r.geometry, material: r.material, skeleton: r.skeleton, joints: [0, 1] });
        linesMesh.mode = glenum.LINES;
        expectRangeError(check, () => new SkinPaletteCodec(linesMesh, good(), 1), 'non triangle mesh rejected');

        // Too many vertices.
        const bigPositions = [];
        const bigJoints = [];
        const bigWeights = [];
        for (let i = 0; i < 4097; i++) {
            bigPositions.push([i * 1e-4, 0, 0]);
            bigJoints.push([0, 0, 0, 0]);
            bigWeights.push([1, 0, 0]);
        }
        const bigRig = makeRigEx({
            positions: bigPositions, joints: bigJoints, weights: bigWeights,
            bonePositions: [[0, 0, 0]]
        });
        expectRangeError(check, () => new SkinPaletteCodec(bigRig.mesh, [identityPalette(1), identityPalette(1)], 1),
            'more than 4096 vertices rejected');

        // Too many joint slots.
        const manyBones = makeRigEx({
            positions: [[0, 0, 0], [1, 0, 0], [0, 1, 0]],
            joints: [[0, 0, 0, 0], [0, 0, 0, 0], [0, 0, 0, 0]],
            weights: [[1, 0, 0], [1, 0, 0], [1, 0, 0]],
            bonePositions: Array.from({ length: 65 }, () => [0, 0, 0])
        });
        expectRangeError(check, () => new SkinPaletteCodec(manyBones.mesh, [identityPalette(65), identityPalette(65)], 1),
            'more than 64 joint slots rejected');

        // Positive weight at or below 1e-3.
        const tinyWeight = makeRigEx({
            positions: [[0, 0, 0], [1, 0, 0], [0, 1, 0]],
            joints: [[0, 1, 0, 1], [0, 1, 0, 1], [0, 1, 0, 1]],
            weights: [[5e-4, 0, 0], [0.5, 0, 0], [0.75, 0, 0]],
            bonePositions: [[0, 0, 0], [0, 0, 0]]
        });
        expectRangeError(check, () => new SkinPaletteCodec(tinyWeight.mesh, good(), 1),
            'positive weight <= 1e-3 rejected');

        // Joint attribute referencing a missing slot.
        const badJointAttr = makeRigEx({
            positions: [[0, 0, 0], [1, 0, 0], [0, 1, 0]],
            joints: [[0, 2, 0, 1], [0, 1, 0, 1], [0, 1, 0, 1]],
            weights: [[0.75, 0, 0], [0.5, 0, 0], [0.5, 0, 0]],
            bonePositions: [[0, 0, 0], [0, 0, 0]]
        });
        expectRangeError(check, () => new SkinPaletteCodec(badJointAttr.mesh, good(), 1),
            'joint attribute out of range rejected');
    }
};

// ---------------------------------------------------------------------------
// projection group
// ---------------------------------------------------------------------------

// Shared rig/codec for the projection cases: a well conditioned low-rank
// family of translations and rotations. The rotation contributes two
// surface directions (the cos/sin plane), so the family has rank 4 and any
// pose of the family lies in the affine span of the training palettes.
function makeProjectionRig() {
    const r = makeRigEx({
        positions: [[0.5, 0.2, 0.1], [1.1, 0.9, 0], [0.2, 1.1, 0.3]],
        joints: [[0, 1, 2, 0], [1, 2, 0, 1], [2, 0, 1, 2]],
        weights: [[0.5, 0.25, 0], [0.3, 0.3, 0.2], [0.4, 0.1, 0.5]],
        bonePositions: [[0, 0, 0], [1, 0, 0], [0, 1, 0]]
    });
    const poseParams = [
        [0, 0, 0], [0.3, 0, 0], [0, 0.5, 0], [0, 0, 0.4], [0.3, 0.5, 0.4], [0.15, 0.25, 0.2]
    ];
    const palettes = poseParams.map(([theta, sx, ty]) => combinePalettes(3, [
        mat4RotationZAbout(theta, [0, 0, 0]),
        mat4Translation(sx, 0, 0),
        mat4Translation(0, ty, 0)
    ]));
    const codec = new SkinPaletteCodec(r.mesh, palettes, 8);
    const testPalette = combinePalettes(3, [
        mat4RotationZAbout(0.2, [0, 0, 0]),
        mat4Translation(0.35, 0, 0),
        mat4Translation(0, 0.1, 0)
    ]);
    return { r, codec, testPalette };
}

const projectionLeastSquares = {
    group: 'projection',
    name: 'least squares on the quantized basis, rank, error and bound',
    run(check) {
        const { r, codec, testPalette } = makeProjectionRig();
        check(codec.basisCount === 4, 'well conditioned low-rank family trains to rank 4');
        const result = codec.project(testPalette, 1e-3);
        check(result.fallback === false, 'in-family pose is compressed, not a routine fallback');
        check(result.rank === 4, 'full rank is needed and selected');
        check(result.coefficients instanceof Float32Array && result.coefficients.length === 4, 'coefficients are float32');
        check(result.palette instanceof Float64Array && result.palette.length === 48, 'reconstruction is float64');

        // Independent reference from the quantized atlas.
        const ref = refPrefixResult(r.geoData, codec.texture.pixels, codec.basisCount, 4, testPalette);
        for (let k = 0; k < 4; k++) {
            check(Math.abs(result.coefficients[k] - Math.fround(ref.coeff[k])) <= 1e-5 * Math.max(1, Math.abs(ref.coeff[k])),
                'coefficient ' + k + ' matches independent least squares');
        }
        let reconDiff = 0;
        for (let e = 0; e < 48; e++) reconDiff = Math.max(reconDiff, Math.abs(result.palette[e] - ref.recon[e]));
        check(reconDiff < 1e-9, 'reconstructed palette matches atlas decode');
        check(Math.abs(result.error - ref.error) < 1e-9, 'error matches independent per-vertex LBS');
        check(Math.abs(result.errorBound - ref.errorBound) <= 1e-9 * Math.max(1, ref.errorBound),
            'errorBound matches the documented accumulation formula');
        check(result.errorBound <= 1e-3, 'selected prefix satisfies maxError');

        // Every shorter prefix must violate maxError (first-passing rule).
        for (let rank = 0; rank < 4; rank++) {
            const shorter = refPrefixResult(r.geoData, codec.texture.pixels, codec.basisCount, rank, testPalette);
            check(shorter.errorBound > 1e-3, 'prefix ' + rank + ' does not satisfy maxError');
        }
    }
};

const projectionRankSweep = {
    group: 'projection',
    name: 'rank is the first prefix whose error bound passes maxError',
    run(check) {
        const { r, codec } = makeProjectionRig();
        // Build a palette as mean + sum alpha_k B_k from the quantized
        // atlas. The surface basis is orthonormal, so the prefix residuals
        // form a controlled, strictly decreasing ladder. The combination is
        // still a finite affine palette.
        const J = 3;
        const matrixSize = J * 16;
        const atlas = codec.texture.pixels;
        const alpha = [0.05, 0.03, 0.015, 0.008];
        const ladder = new Float32Array(matrixSize);
        for (let e = 0; e < matrixSize; e++) {
            let value = atlas[e];
            for (let k = 0; k < alpha.length; k++) value += alpha[k] * atlas[(k + 1) * matrixSize + e];
            ladder[e] = value;
        }
        const bounds = [];
        for (let rank = 0; rank <= codec.basisCount; rank++) {
            bounds.push(refPrefixResult(r.geoData, atlas, codec.basisCount, rank, ladder).errorBound);
        }
        for (let i = 1; i < bounds.length; i++) {
            check(bounds[i] < bounds[i - 1], 'reference bounds strictly decrease at prefix ' + i);
        }
        const cases = [
            { maxError: bounds[0] * 2, expectedRank: 0 },
            { maxError: (bounds[0] + bounds[1]) / 2, expectedRank: 1 },
            { maxError: (bounds[1] + bounds[2]) / 2, expectedRank: 2 },
            { maxError: (bounds[2] + bounds[3]) / 2, expectedRank: 3 },
            { maxError: (bounds[3] + bounds[4]) / 2, expectedRank: 4 },
            { maxError: bounds[4] / 2, expectedRank: -1 }
        ];
        for (const c of cases) {
            const result = codec.project(ladder, c.maxError);
            check(result.rank === c.expectedRank,
                'maxError ' + c.maxError.toExponential(2) + ' selects rank ' + c.expectedRank + ' (got ' + result.rank + ')');
            check(result.fallback === (c.expectedRank === -1), 'fallback flag agrees with rank');
        }
        // The recovered coefficients match the constructed combination.
        const full = codec.project(ladder, (bounds[3] + bounds[4]) / 2);
        check(full.rank === 4, 'full rank for the constructed palette');
        for (let k = 0; k < 4; k++) {
            check(Math.abs(full.coefficients[k] - alpha[k]) < 1e-4,
                'coefficient ' + k + ' recovers the constructed alpha');
        }
    }
};

const projectionFallback = {
    group: 'projection',
    name: 'out-of-subspace fallback and honest non-fallback',
    run(check) {
        const r = makeRigEx({
            positions: [[0, 0, 0], [1, 0, 0], [0, 1, 0]],
            joints: [[0, 1, 0, 1], [0, 1, 0, 1], [0, 1, 0, 1]],
            weights: [[0.75, 0, 0], [0.25, 0, 0], [0.5, 0, 0]],
            bonePositions: [[0, 0, 0], [0, 0, 0]]
        });
        const codec = new SkinPaletteCodec(r.mesh, [
            translationPalette(2, [null, [0, 0, 0]]),
            translationPalette(2, [null, [1, 0, 0]]),
            translationPalette(2, [null, [2, 0, 0]])
        ], 4);
        check(codec.basisCount === 1, 'x-translation family has rank 1');

        const outside = translationPalette(2, [null, [0, 0.5, 0]]);
        const result = codec.project(outside, 1e-3);
        check(result.fallback === true, 'out-of-subspace pose falls back');
        check(result.rank === -1, 'fallback rank is -1');
        check(result.coefficients instanceof Float32Array && result.coefficients.length === 0, 'fallback coefficients are empty');
        check(result.palette instanceof Float32Array && result.palette !== outside, 'fallback palette is an independent copy');
        let identical = true;
        for (let i = 0; i < outside.length; i++) identical = identical && result.palette[i] === outside[i];
        check(identical, 'fallback palette equals the input');
        check(result.error === 0 && result.errorBound === 0, 'fallback error and bound are zero');
        outside[28] = 99;
        check(result.palette[28] === 0, 'fallback copy is not affected by later input mutation');
        outside[28] = 0;

        // A huge maxError must not fall back: the mean is good enough.
        const loose = codec.project(translationPalette(2, [null, [0, 0.5, 0]]), 100);
        check(loose.fallback === false && loose.rank === 0, 'large maxError uses the mean, not a fallback');

        // An in-subspace pose with sane maxError compresses (no routine fallback).
        const inside = codec.project(translationPalette(2, [null, [1.5, 0, 0]]), 1e-3);
        check(inside.fallback === false && inside.rank === 1, 'in-subspace pose compresses');
    }
};

const projectionIndependence = {
    group: 'projection',
    name: 'input and result independence, project validation',
    run(check) {
        const { codec, testPalette } = makeProjectionRig();
        const a = codec.project(testPalette, 1e-3);
        const b = codec.project(testPalette, 1e-3);
        check(a !== b && a.coefficients !== b.coefficients && a.palette !== b.palette,
            'every project call returns fresh objects');
        let equal = a.rank === b.rank && a.error === b.error;
        for (let k = 0; k < a.coefficients.length; k++) equal = equal && a.coefficients[k] === b.coefficients[k];
        check(equal, 'repeated projection is deterministic');
        a.palette[0] = 12345;
        check(b.palette[0] !== 12345, 'mutating one result does not leak into another');

        const input = Float32Array.from(testPalette);
        const before = codec.project(input, 1e-3);
        input[0] = 77;
        check(before.palette[0] !== 77 || before.rank === -1, 'result does not alias the input palette');

        expectRangeError(check, () => codec.project(new Float32Array(10), 1e-3), 'wrong palette length rejected');
        expectRangeError(check, () => codec.project([1, 2, 3], 1e-3), 'non Float32Array palette rejected');
        const nanPalette = Float32Array.from(testPalette);
        nanPalette[3] = NaN;
        expectRangeError(check, () => codec.project(nanPalette, 1e-3), 'NaN palette rejected');
        const hugePalette = Float32Array.from(testPalette);
        hugePalette[12] = 1e4 + 1;
        expectRangeError(check, () => codec.project(hugePalette, 1e-3), 'component above 1e4 rejected');
        const skewPalette = Float32Array.from(testPalette);
        skewPalette[15] = 0;
        expectRangeError(check, () => codec.project(skewPalette, 1e-3), 'non affine palette rejected');
        expectRangeError(check, () => codec.project(testPalette, -1), 'negative maxError rejected');
        expectRangeError(check, () => codec.project(testPalette, NaN), 'NaN maxError rejected');
    }
};

const projectionBoundFormula = {
    group: 'projection',
    name: 'error bound covers shader accumulation with max(1, S)',
    run(check) {
        // Vertex with four effective slots and negative coordinates.
        const r = makeRigEx({
            positions: [[-0.5, 2, -1], [0.25, -0.5, 0.75], [1, 1, 1]],
            joints: [[0, 1, 2, 0], [1, 2, 0, 1], [2, 0, 1, 2]],
            weights: [[0.3, 0.3, 0.2], [0.3, 0.3, 0.2], [0.4, 0.1, 0.5]],
            bonePositions: [[0, 0, 0], [0, 0, 0], [0, 0, 0]]
        });
        const palettes = [
            translationPalette(3, [[0, 0, 0], [0, 0, 0], [0, 0, 0]]),
            translationPalette(3, [[0.8, 0, 0], [0, 0, 0], [0, 0, 0]]),
            translationPalette(3, [[0, 0, 0], [0, 0.6, 0], [0, 0, 0]]),
            translationPalette(3, [[0, 0, 0], [0, 0, 0], [0, 0, 0.4]])
        ];
        const codec = new SkinPaletteCodec(r.mesh, palettes, 8);
        const testPalette = translationPalette(3, [[0.5, 0, 0], [0, 0.45, 0], [0, 0, 0.3]]);
        const result = codec.project(testPalette, 1e-3);
        check(result.fallback === false, 'pose inside the trained family compresses');
        const ref = refPrefixResult(r.geoData, codec.texture.pixels, codec.basisCount, result.rank, testPalette);
        check(Math.abs(result.errorBound - ref.errorBound) <= 1e-9 * Math.max(1, ref.errorBound),
            'errorBound matches the documented S formula');
        check(result.errorBound >= result.error, 'bound never undercuts the measured error');

        // Tiny scene: S < 1, so the max(1, S) clamp pins the slack to 64 * 2^-23.
        const tiny = makeRigEx({
            positions: [[1e-4, 0, 0], [0, 1e-4, 0], [0, 0, 1e-4]],
            joints: [[0, 0, 0, 0], [0, 0, 0, 0], [0, 0, 0, 0]],
            weights: [[1, 0, 0], [1, 0, 0], [1, 0, 0]],
            bonePositions: [[0, 0, 0]]
        });
        const tinyCodec = new SkinPaletteCodec(tiny.mesh, [
            translationPalette(1, [[0, 0, 0]]),
            translationPalette(1, [[1e-4, 0, 0]]),
            translationPalette(1, [[2e-4, 0, 0]])
        ], 2);
        const tinyResult = tinyCodec.project(translationPalette(1, [[1.5e-4, 0, 0]]), 1e-3);
        check(tinyResult.fallback === false, 'tiny in-family pose compresses');
        check(Math.abs((tinyResult.errorBound - tinyResult.error) - 64 * Math.pow(2, -23)) < 1e-12,
            'max(1, S) clamp keeps the slack at 64 * 2^-23');
    }
};

// ---------------------------------------------------------------------------
// pipeline group
// ---------------------------------------------------------------------------

function decodeAtlasBone(atlasPixels, J, coefficients, rank, joint, element) {
    const matrixSize = J * 16;
    let value = atlasPixels[joint * 16 + element];
    for (let k = 0; k < rank; k++) {
        value += coefficients[k] * atlasPixels[(k + 1) * matrixSize + joint * 16 + element];
    }
    return value;
}

const pipelineCompressedDraw = {
    group: 'pipeline',
    name: 'compressed draw uploads atlas and coefficients through real GLProgram',
    run(check) {
        const r = rig();
        const p0 = r.palette();
        r.bones[1].position.x = 2;
        r.prepare();
        const p1 = r.palette();
        const codec = new SkinPaletteCodec(r.mesh, [p0, p1], 1);
        r.bones[1].position.x = 1.2;
        r.prepare();
        check(r.mesh.setSkinCompression(codec, 1e-3) === r.mesh, 'setSkinCompression returns the mesh');
        r.renderer.render(r.scene, r.camera, true);
        const d = r.draws.at(-1);

        check(d.program instanceof GLProgram, 'draw used a real GLProgram');
        check(d.uniforms.skinCodecRank === 1, 'rank 1 uploaded');
        check(d.uniforms.skinCodecCoefficients.length === 1, 'coefficients padded to max(1, basisCount)');
        check(typeof d.uniforms.skinCodecTexture === 'number', 'atlas texture unit uploaded');
        check(!d.calls.some(c => c.uniform === 'skinMatrix'), 'compressed draw never uploads the full palette');
        const atlas = d.textures.find(t => t.unit === d.uniforms.skinCodecTexture);
        check(atlas && atlas.width === 8 && atlas.height === 2 && atlas.pixels.length === 64, 'atlas bound with codec contents');

        // Emulate the documented shader decode from the uploaded data and
        // compare with the mesh state snapshot.
        const state = r.mesh.skinCompressionState;
        check(state && state.rank === 1 && state.fallback === false, 'mesh state snapshot of the compressed draw');
        let decodeDiff = 0;
        for (let j = 0; j < 2; j++) {
            for (let e = 0; e < 16; e++) {
                decodeDiff = Math.max(decodeDiff, Math.abs(
                    decodeAtlasBone(atlas.pixels, 2, d.uniforms.skinCodecCoefficients, 1, j, e) - state.palette[j * 16 + e]
                ));
            }
        }
        check(decodeDiff < 1e-6, 'atlas + coefficients decode to the projected palette');

        // The decode path is in the real generated vertex code.
        check(/#define\s+SKIN_CODEC(?:\s|$)/.test(d.vertexCode), 'SKIN_CODEC define in vertex code');
        check(d.vertexCode.includes('#define SKIN_CODEC_BASIS_COUNT 1'), 'basis count define in vertex code');
        check(d.vertexCode.includes('getSkinCodecMatrix'), 'decode function in vertex code');
        check(d.vertexCode.includes('skinCodecRank >= 0'), 'rank guard in vertex code');

        // Same decode path for preZ and shadow depth materials, verified
        // from their own generated vertex code and uploaded atlas/coeff.
        const prez = r.submit(r.mesh, new Material({ shader: library.get('clay.prez') }));
        check(/#define\s+SKIN_CODEC(?:\s|$)/.test(prez.vertexCode) && prez.vertexCode.includes('getSkinCodecMatrix'),
            'preZ material uses the codec decode path');
        check(prez.uniforms.skinCodecRank === 1, 'preZ draw uploads the rank');
        const prezAtlas = prez.textures.find(t => t.unit === prez.uniforms.skinCodecTexture);
        check(prezAtlas && Math.abs(
            decodeAtlasBone(prezAtlas.pixels, 2, prez.uniforms.skinCodecCoefficients, 1, 1, 12) - state.palette[28]
        ) < 1e-6, 'preZ atlas and coefficients decode the same palette');

        const depth = r.submit(r.mesh, new Material({
            shader: new Shader(Shader.source('clay.sm.depth.vertex'), Shader.source('clay.sm.depth.fragment'))
        }));
        check(/#define\s+SKIN_CODEC(?:\s|$)/.test(depth.vertexCode) && depth.vertexCode.includes('getSkinCodecMatrix'),
            'shadow depth material uses the codec decode path');
        check(depth.uniforms.skinCodecRank === 1, 'shadow depth draw uploads the rank');
        const depthAtlas = depth.textures.find(t => t.unit === depth.uniforms.skinCodecTexture);
        check(depthAtlas && Math.abs(
            decodeAtlasBone(depthAtlas.pixels, 2, depth.uniforms.skinCodecCoefficients, 1, 1, 12) - state.palette[28]
        ) < 1e-6, 'shadow depth atlas and coefficients decode the same palette');

        check(true, 'NOTE: the recording device does not execute GLSL; '
            + 'the decode path is verified against the generated vertexCode and the uploaded atlas/coefficients, not GPU execution');
    }
};

const pipelineSharedMaterial = {
    group: 'pipeline',
    name: 'two meshes sharing one material and one codec stay per-mesh',
    run(check) {
        const r = rig();
        const p0 = r.palette();
        r.bones[1].position.x = 2;
        r.prepare();
        const p1 = r.palette();
        const codec = new SkinPaletteCodec(r.mesh, [p0, p1], 1);

        // Second character: own skeleton, shared geometry and material.
        const root2 = new Node();
        r.scene.add(root2);
        const bones2 = [new Node(), new Node()];
        for (const b of bones2) root2.add(b);
        r.scene.update();
        const skeleton2 = new Skeleton();
        skeleton2.joints = bones2.map((node, index) => new Joint({ name: 'c' + index, node, index }));
        skeleton2.updateJointMatrices();
        skeleton2.updateJointsBoundingBoxes(r.geometry);
        skeleton2.update();
        const mesh2 = new Mesh({
            geometry: r.geometry, material: r.material, skeleton: skeleton2,
            joints: [0, 1], frustumCulling: false
        });
        r.scene.add(mesh2);

        check(r.mesh.setSkinCompression(codec, 1e-3) === r.mesh, 'codec bound to the first mesh');
        check(mesh2.setSkinCompression(codec, 1e-3) === mesh2, 'same codec lent to the second mesh');

        // Pose mesh1 inside the subspace, mesh2 outside of it.
        r.bones[1].position.x = 1.5;
        bones2[1].position.y = 3;
        r.scene.update();
        r.skeleton.update();
        skeleton2.update();
        r.renderer.render(r.scene, r.camera, true);
        const d1 = r.draws.at(-2);
        const d2 = r.draws.at(-1);

        check(d1.uniforms.skinCodecRank === 1 && !d1.calls.some(c => c.uniform === 'skinMatrix'),
            'first mesh draws compressed');
        check(d2.uniforms.skinCodecRank === -1 && d2.uniforms.skinMatrix[29] === 3,
            'second mesh falls back to the full palette');
        check(d1.program === d2.program, 'shared material and basis count share one program');
        check(r.mesh.skinCompressionState.fallback === false
            && mesh2.skinCompressionState.fallback === true,
            'projection state is per mesh');
        check(r.mesh.skinCompressionState.coefficients[0] === d1.uniforms.skinCodecCoefficients[0],
            'first draw carries the first mesh coefficients');
        check(d1.uniforms.skinCodecCoefficients[0] !== 0 && d2.uniforms.skinCodecCoefficients[0] === 0,
            'interleaved draws do not cross coefficients');

        // Re-render with different ranks: no recompilation.
        const compilesBefore = r.gl.calls.filter(c => c.name === 'shaderSource').length;
        r.bones[1].position.x = 0.4;
        r.scene.update();
        r.skeleton.update();
        skeleton2.update();
        r.renderer.render(r.scene, r.camera, true);
        const compilesAfter = r.gl.calls.filter(c => c.name === 'shaderSource').length;
        check(compilesAfter === compilesBefore, 'rank and codec state changes never recompile');
        check(r.draws.at(-2).program === d1.program, 'program object is stable across draws');
    }
};

const pipelineCacheAndToggle = {
    group: 'pipeline',
    name: 'disable/reenable, basisCount cache identity and binding preservation',
    run(check) {
        const r = rig();
        const p0 = r.palette();
        r.bones[1].position.x = 2;
        r.prepare();
        const p1 = r.palette();
        const codec1 = new SkinPaletteCodec(r.mesh, [p0, p1], 1);
        const codec2 = new SkinPaletteCodec(r.mesh, [
            translationPalette(2, [null, [0, 0, 0]]),
            translationPalette(2, [null, [1, 0, 0]]),
            translationPalette(2, [null, [0, 1, 0]])
        ], 2);
        check(codec2.basisCount === 2, 'second codec has a different basis count');
        r.bones[1].position.x = 1.2;
        r.prepare();

        const compiles = () => r.gl.calls.filter(c => c.name === 'shaderSource').length;

        r.mesh.setSkinCompression(codec1, 1e-3);
        r.renderer.render(r.scene, r.camera, true);
        const program1 = r.draws.at(-1).program;
        check(r.draws.at(-1).uniforms.skinCodecRank === 1, 'compressed draw with first codec');

        r.mesh.setSkinCompression(null);
        r.renderer.render(r.scene, r.camera, true);
        const off = r.draws.at(-1);
        check(off.program !== program1, 'disabling switches the program');
        check(off.uniforms.skinMatrix && off.uniforms.skinMatrix.length === 32, 'disabled draw uploads the full palette');
        check(!('skinCodecRank' in off.uniforms), 'disabled draw uploads no codec uniforms');
        check(!/#define\s+SKIN_CODEC(?:\s|$)/.test(off.program.vertexCode), 'disabled program has no SKIN_CODEC define');
        check(r.mesh.skinCompressionState === null, 'disabling clears the mesh state');

        r.mesh.setSkinCompression(codec1, 1e-3);
        const beforeReenable = compiles();
        r.renderer.render(r.scene, r.camera, true);
        check(r.draws.at(-1).program === program1, 're-enabling reuses the cached program');
        check(compiles() === beforeReenable, 're-enabling does not recompile');

        r.mesh.setSkinCompression(codec2, 1e-3);
        const beforeCodec2 = compiles();
        r.renderer.render(r.scene, r.camera, true);
        const program2 = r.draws.at(-1).program;
        check(program2 !== program1, 'a different basisCount builds a different program');
        check(program2.vertexCode.includes('#define SKIN_CODEC_BASIS_COUNT 2'), 'basis count is part of the cache identity');
        check(compiles() > beforeCodec2, 'new basis count compiles once');

        r.mesh.setSkinCompression(codec1, 1e-3);
        const beforeBack = compiles();
        r.renderer.render(r.scene, r.camera, true);
        check(r.draws.at(-1).program === program1, 'switching back hits the cache');
        check(compiles() === beforeBack, 'switching back does not recompile');

        // Failed bindings keep the previous codec.
        const other = makeRigEx({
            positions: [[0, 0, 0], [1, 0, 0], [0, 1, 0], [0, 0, 1]],
            joints: [[0, 1, 0, 1], [0, 1, 0, 1], [0, 1, 0, 1], [0, 1, 0, 1]],
            weights: [[0.5, 0, 0], [0.5, 0, 0], [0.5, 0, 0], [0.5, 0, 0]],
            bonePositions: [[0, 0, 0], [0, 0, 0]]
        });
        const codec3 = new SkinPaletteCodec(other.mesh, [identityPalette(2), translationPalette(2, [null, [1, 0, 0]])], 1);
        expectRangeError(check, () => r.mesh.setSkinCompression(codec3, 1e-3), 'incompatible codec rejected');
        expectRangeError(check, () => r.mesh.setSkinCompression(codec1, -1), 'negative maxError rejected');
        expectRangeError(check, () => r.mesh.setSkinCompression({}, 1e-3), 'non codec rejected');
        r.renderer.render(r.scene, r.camera, true);
        check(r.draws.at(-1).program === program1, 'failed binding keeps the previous codec');
        check(r.draws.at(-1).uniforms.skinCodecRank === 1, 'previous binding still compresses');
    }
};

const pipelineFallbackPaths = {
    group: 'pipeline',
    name: 'fallback reaches the uniform and the bone-texture path, zero rank codec',
    run(check) {
        const r = rig();
        const p0 = r.palette();
        r.bones[1].position.x = 2;
        r.prepare();
        const p1 = r.palette();
        const codec = new SkinPaletteCodec(r.mesh, [p0, p1], 1);
        r.mesh.setSkinCompression(codec, 1e-3);
        r.bones[1].position.y = 3;
        r.prepare();
        r.renderer.render(r.scene, r.camera, true);
        const d = r.draws.at(-1);
        check(d.uniforms.skinCodecRank === -1, 'fallback rank uploaded');
        check(Array.from(d.uniforms.skinCodecCoefficients).every(v => v === 0), 'fallback coefficients are zero padded');
        check(d.uniforms.skinMatrix.length === 32 && d.uniforms.skinMatrix[29] === 3, 'uniform fallback uploads the full palette');
        const state = r.mesh.skinCompressionState;
        check(state.fallback === true && state.palette instanceof Float32Array && state.palette[29] === 3,
            'fallback state snapshot holds the exact palette copy');

        // Bone texture fallback path.
        const rec = recorder();
        rec.renderer.maxJointNumber = 0;
        const dt = rec.submit(r.mesh);
        check(dt.vertexCode.includes('#define USE_SKIN_MATRICES_TEXTURE'), 'texture skinning variant compiled');
        check(/#define\s+SKIN_CODEC(?:\s|$)/.test(dt.vertexCode), 'codec define coexists with the texture variant');
        check(dt.uniforms.skinCodecRank === -1, 'texture path fallback rank uploaded');
        const full = dt.textures.find(t => t.unit === dt.uniforms.skinMatricesTexture);
        check(full && full.pixels[29] === 3, 'bone texture carries the exact palette');

        // Zero rank codec: only the mean row, rank 0 uploads.
        const zeroCodec = new SkinPaletteCodec(r.mesh, [identityPalette(2), identityPalette(2), identityPalette(2)], 3);
        check(zeroCodec.basisCount === 0 && zeroCodec.texture.height === 1, 'zero rank codec atlas');
        r.bones[0].position.set(0, 0, 0);
        r.bones[1].position.set(0, 0, 0);
        r.prepare();
        r.mesh.setSkinCompression(zeroCodec, 1e-3);
        const dz = r.submit(r.mesh);
        check(dz.uniforms.skinCodecRank === 0, 'zero rank draw uploads rank 0');
        check(dz.uniforms.skinCodecCoefficients.length === 1 && dz.uniforms.skinCodecCoefficients[0] === 0,
            'zero rank coefficients padded to max(1, 0)');
        check(!dz.calls.some(c => c.uniform === 'skinMatrix'), 'zero rank draw does not upload the full palette');
        check(dz.vertexCode.includes('#define SKIN_CODEC_BASIS_COUNT 0'), 'zero basis count define');
    }
};

const pipelineCulling = {
    group: 'pipeline',
    name: 'culling bounds expand by maxError without polluting the shared bounds',
    run(check) {
        const r = rig();
        r.mesh.frustumCulling = true;
        r.camera.position.set(0, 0, 0);
        r.camera.update();
        const p00 = r.camera.projectionMatrix.array[0];
        check(p00 > 0, 'perspective projection available');

        const p0 = r.palette();
        r.bones[1].position.x = 2;
        r.prepare();
        const p1 = r.palette();
        const codec = new SkinPaletteCodec(r.mesh, [p0, p1], 1);

        // Pose the skeleton so the bounds sit just outside the frustum on +x.
        r.bones[0].position.set(3, 0, -5);
        r.bones[1].position.set(3, 0, -5);
        r.prepare();
        const bbox = r.skeleton.boundingBox;
        const targetMinX = -bbox.min.array[2] / p00 + 0.5;
        const shift = targetMinX - bbox.min.array[0];
        r.bones[0].position.x += shift;
        r.bones[1].position.x += shift;
        r.prepare();
        check(Math.abs(r.skeleton.boundingBox.min.array[0] - targetMinX) < 1e-3, 'bounds placed at the frustum edge');

        const view = r.camera.viewMatrix.array;
        const minSnapshot = Float64Array.from(r.skeleton.boundingBox.min.array);
        const maxSnapshot = Float64Array.from(r.skeleton.boundingBox.max.array);

        r.mesh.setSkinCompression(codec, 1e-3);
        check(r.scene.isFrustumCulled(r.mesh, r.camera, view) === true,
            'tight maxError keeps the mesh culled');
        r.mesh.setSkinCompression(codec, 1.0);
        check(r.scene.isFrustumCulled(r.mesh, r.camera, view) === false,
            'maxError expansion makes the mesh visible');

        // The shared skeleton bounds are never modified by culling.
        let untouched = true;
        for (let i = 0; i < 3; i++) {
            untouched = untouched
                && r.skeleton.boundingBox.min.array[i] === minSnapshot[i]
                && r.skeleton.boundingBox.max.array[i] === maxSnapshot[i];
        }
        check(untouched, 'shared skeleton bounds are not modified');

        // A second mesh on the same skeleton without compression still culls
        // with the original bounds: the expansion does not leak.
        const mesh2 = new Mesh({
            geometry: r.geometry, material: r.material, skeleton: r.skeleton,
            joints: [0, 1], frustumCulling: true
        });
        check(r.scene.isFrustumCulled(mesh2, r.camera, view) === true,
            'uncompressed mesh on the same skeleton stays culled');

        // Disabling compression restores the tight bounds.
        r.mesh.setSkinCompression(null);
        check(r.scene.isFrustumCulled(r.mesh, r.camera, view) === true,
            'disabled compression culls with the original bounds');
    }
};

const pipelineStateAndOwnership = {
    group: 'pipeline',
    name: 'state snapshots are independent and shared objects are not polluted',
    run(check) {
        const r = rig();
        const p0 = r.palette();
        r.bones[1].position.x = 2;
        r.prepare();
        const p1 = r.palette();
        const codec = new SkinPaletteCodec(r.mesh, [p0, p1], 1);
        r.mesh.setSkinCompression(codec, 1e-3);

        const atlasSnapshot = Float32Array.from(codec.texture.pixels);
        const positionSnapshot = Float32Array.from(r.geometry.attributes.position.value);

        r.bones[1].position.x = 1.2;
        r.prepare();
        r.renderer.render(r.scene, r.camera, true);
        const state1 = r.mesh.skinCompressionState;
        const state1Coeff = state1.coefficients[0];
        const state1Palette28 = state1.palette[28];

        r.bones[1].position.x = 1.7;
        r.prepare();
        r.renderer.render(r.scene, r.camera, true);
        const state2 = r.mesh.skinCompressionState;

        check(state1.rank === 1 && state2.rank === 1, 'both poses draw compressed');
        check(state1 !== state2 && state1.coefficients !== state2.coefficients && state1.palette !== state2.palette,
            'each draw produces an independent state snapshot');
        check(state1.coefficients[0] === state1Coeff && state1.palette[28] === state1Palette28,
            'older snapshots are not rewritten by later draws');
        check(state1.coefficients[0] !== state2.coefficients[0], 'poses produce distinct coefficients');

        // The borrowed codec and the skeleton are not polluted by projection.
        let atlasIntact = true;
        for (let i = 0; i < atlasSnapshot.length; i++) atlasIntact = atlasIntact && codec.texture.pixels[i] === atlasSnapshot[i];
        check(atlasIntact, 'codec atlas is not mutated by rendering');
        check(r.skeleton._skinMatricesArray[16 + 12] === Math.fround(1.7), 'skeleton keeps the true current palette');
        check(state2.palette !== r.skeleton._skinMatricesArray, 'projection does not alias skeleton storage');

        let geometryIntact = true;
        const positions = r.geometry.attributes.position.value;
        for (let i = 0; i < positions.length; i++) geometryIntact = geometryIntact && positions[i] === positionSnapshot[i];
        check(geometryIntact, 'source geometry is not mutated');

        // project() does not mutate its input palette.
        const input = r.palette();
        const inputSnapshot = Float32Array.from(input);
        codec.project(input, 1e-3);
        let inputIntact = true;
        for (let i = 0; i < input.length; i++) inputIntact = inputIntact && input[i] === inputSnapshot[i];
        check(inputIntact, 'project does not mutate the input palette');

        // Disabling keeps the borrowed codec and skeleton alive.
        r.mesh.setSkinCompression(null);
        check(r.mesh.skinCompressionState === null, 'state cleared on disable');
        const stillWorks = codec.project(p1, 1e-3);
        check(stillWorks.fallback === false && stillWorks.rank === 1, 'borrowed codec still projects after disable');
        check(codec.texture.pixels.length === atlasSnapshot.length, 'borrowed codec atlas survives disable');
        check(r.skeleton.joints.length === 2 && r.skeleton.getSubSkinMatrices(r.mesh.__uid__, r.mesh.joints).length === 32,
            'skeleton survives disable');
        r.renderer.render(r.scene, r.camera, true);
        check(r.draws.at(-1).uniforms.skinMatrix[28] === Math.fround(1.7), 'disabled mesh renders the full palette again');
    }
};

export default [
    metricSurfaceModes,
    metricRankDeficiency,
    metricInverseBind,
    metricKeepThreshold,
    metricAtlasAndValidation,
    projectionLeastSquares,
    projectionRankSweep,
    projectionFallback,
    projectionIndependence,
    projectionBoundFormula,
    pipelineCompressedDraw,
    pipelineSharedMaterial,
    pipelineCacheAndToggle,
    pipelineFallbackPaths,
    pipelineCulling,
    pipelineStateAndOwnership
];
