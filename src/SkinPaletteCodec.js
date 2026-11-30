/**
 * Shared low-rank skin palette codec.
 *
 * A SkinPaletteCodec is trained on a set of reference pose palettes of one
 * skinned mesh. It factorizes the *surface* deformation those palettes
 * produce on the actual bind vertices (not the raw matrix elements) into a
 * mean palette plus a small set of basis palettes. At runtime a current
 * palette is projected onto that basis so only a few coefficients have to be
 * uploaded per draw. When the projection can not stay inside the allowed
 * surface error, the caller falls back to the plain full palette.
 *
 * Training and projection inputs are copied, later mutation of the training
 * arrays does not affect the codec. One codec can be shared by every mesh
 * whose geometry, local joint mapping and skeleton structure are identical
 * to the training mesh; evaluation state lives on each mesh, not here.
 */
import Texture2D from './Texture2D';
import Texture from './Texture';
import glenum from './core/glenum';

// Same threshold as the legacy clay.chunk.skin_matrix shader chunk.
var WEIGHT_THRESHOLD = 1e-4;
var MIN_POSITIVE_WEIGHT = 1e-3;
var MAX_VERTICES = 4096;
var MAX_JOINTS = 64;
var MIN_PALETTES = 2;
var MAX_PALETTES = 32;
var MAX_RANK = 8;
var MAX_MATRIX_COMPONENT = 1e4;
var AFFINE_TOLERANCE = 1e-6;
var EIGENVALUE_KEEP = 1e-12;
// Conservative number of float rounding terms accumulated by the shader
// when it reconstructs one palette matrix and blends the vertices.
var FLOAT_ACCUMULATION_TERMS = 64;
var FLOAT32_EPSILON = Math.pow(2, -23);

function fail(message) {
    throw new RangeError('clay.SkinPaletteCodec: ' + message);
}

function isFiniteNumber(value) {
    return typeof value === 'number' && isFinite(value);
}

function isInteger(value) {
    return isFiniteNumber(value) && Math.floor(value) === value;
}

/**
 * Validate the bind mesh and copy everything the codec needs from it.
 * Shared by the constructor and the compatibility check so a lent codec is
 * held to exactly the same rules as the training mesh.
 */
function readBindMesh(mesh) {
    if (!mesh || typeof mesh.isSkinnedMesh !== 'function' || !mesh.isSkinnedMesh()) {
        fail('mesh must be a skinned mesh with a skeleton and joints');
    }
    if (typeof mesh.isInstancedMesh === 'function' && mesh.isInstancedMesh()) {
        fail('instanced meshes are not supported');
    }
    if (mesh.offsetMatrix) {
        fail('meshes with offsetMatrix are not supported');
    }
    if (mesh.mode != null && mesh.mode !== glenum.TRIANGLES) {
        fail('only triangle meshes are supported');
    }
    var geometry = mesh.geometry;
    if (!geometry) {
        fail('mesh has no geometry');
    }
    if (geometry.morphAttributes || geometry.morphTargets
        || mesh.morphWeights || mesh.morphTargetDictionary
    ) {
        fail('morph targets are not supported');
    }
    var skeleton = mesh.skeleton;
    var skeletonJointCount = (skeleton.joints && skeleton.joints.length) || 0;
    if (skeletonJointCount < 1) {
        fail('skeleton has no joints');
    }
    var meshJoints = mesh.joints;
    var jointCount = meshJoints.length;
    if (jointCount < 1 || jointCount > MAX_JOINTS) {
        fail('joint slot count must be between 1 and ' + MAX_JOINTS);
    }
    var jointsMap = new Array(jointCount);
    for (var i = 0; i < jointCount; i++) {
        var idx = meshJoints[i];
        if (!isInteger(idx) || idx < 0 || idx >= skeletonJointCount) {
            fail('illegal joint mapping at slot ' + i);
        }
        jointsMap[i] = idx;
    }

    var attributes = geometry.attributes || {};
    var positionAttr = attributes.position;
    var jointAttr = attributes.joint;
    var weightAttr = attributes.weight;
    if (!positionAttr || !jointAttr || !weightAttr) {
        fail('geometry must have position, joint and weight attributes');
    }
    var vertexCount = geometry.vertexCount;
    if (!isInteger(vertexCount) || vertexCount < 1 || vertexCount > MAX_VERTICES) {
        fail('vertex count must be an integer between 1 and ' + MAX_VERTICES);
    }
    var attributeList = [
        [positionAttr, 3, 'position'],
        [jointAttr, 4, 'joint'],
        [weightAttr, 3, 'weight']
    ];
    for (var a = 0; a < attributeList.length; a++) {
        var attr = attributeList[a][0];
        var size = attributeList[a][1];
        var name = attributeList[a][2];
        if (attr.type !== 'float' || !(attr.value instanceof Float32Array)) {
            fail(name + ' attribute must be a tight float attribute');
        }
        if (attr.size !== size || attr.value.length !== vertexCount * size) {
            fail(name + ' attribute is not complete and tightly packed');
        }
    }

    // Copy so later mutation of the geometry can not leak into the codec.
    var positions = new Float32Array(positionAttr.value);
    var joints = new Float32Array(jointAttr.value);
    var weights = new Float32Array(weightAttr.value);

    for (var v = 0; v < vertexCount; v++) {
        for (var s = 0; s < 4; s++) {
            var jointIdx = joints[v * 4 + s];
            if (!isInteger(jointIdx) || jointIdx < 0 || jointIdx >= jointCount) {
                fail('joint attribute references an invalid joint slot');
            }
        }
        for (var w = 0; w < 3; w++) {
            var weight = weights[v * 3 + w];
            if (!isFiniteNumber(weight)) {
                fail('weight attribute contains non finite values');
            }
            if (weight > 0 && weight <= MIN_POSITIVE_WEIGHT) {
                fail('positive weights must be greater than ' + MIN_POSITIVE_WEIGHT);
            }
        }
    }

    return {
        positions: positions,
        joints: joints,
        weights: weights,
        vertexCount: vertexCount,
        jointCount: jointCount,
        jointsMap: jointsMap,
        skeletonJointCount: skeletonJointCount
    };
}

function validatePalette(palette, jointCount, what) {
    if (!(palette instanceof Float32Array)) {
        fail(what + ' must be a Float32Array');
    }
    if (palette.length !== jointCount * 16) {
        fail(what + ' must have exactly 16 * ' + jointCount + ' components');
    }
    for (var j = 0; j < jointCount; j++) {
        var offset = j * 16;
        for (var e = 0; e < 16; e++) {
            var value = palette[offset + e];
            if (!isFiniteNumber(value)) {
                fail(what + ' must only contain finite components');
            }
            if (Math.abs(value) > MAX_MATRIX_COMPONENT) {
                fail(what + ' components must not exceed ' + MAX_MATRIX_COMPONENT);
            }
        }
        if (Math.abs(palette[offset + 3]) > AFFINE_TOLERANCE
            || Math.abs(palette[offset + 7]) > AFFINE_TOLERANCE
            || Math.abs(palette[offset + 11]) > AFFINE_TOLERANCE
            || Math.abs(palette[offset + 15] - 1) > AFFINE_TOLERANCE
        ) {
            fail(what + ' must contain finite affine matrices');
        }
    }
}

/**
 * Per-vertex effective slots under the legacy shader rule: the first weight
 * always applies, the second and third only above 1e-4 and the implicit
 * fourth weight (1 - x - y - z) only above 1e-4.
 */
function buildSlots(joints, weights, vertexCount) {
    var slotJoints = new Uint8Array(vertexCount * 4);
    var slotWeights = new Float64Array(vertexCount * 4);
    var slotCounts = new Uint8Array(vertexCount);
    for (var v = 0; v < vertexCount; v++) {
        var w0 = weights[v * 3];
        var w1 = weights[v * 3 + 1];
        var w2 = weights[v * 3 + 2];
        var count = 0;
        slotJoints[v * 4] = joints[v * 4];
        slotWeights[v * 4] = w0;
        count++;
        if (w1 > WEIGHT_THRESHOLD) {
            slotJoints[v * 4 + count] = joints[v * 4 + 1];
            slotWeights[v * 4 + count] = w1;
            count++;
        }
        if (w2 > WEIGHT_THRESHOLD) {
            slotJoints[v * 4 + count] = joints[v * 4 + 2];
            slotWeights[v * 4 + count] = w2;
            count++;
        }
        var w3 = 1 - w0 - w1 - w2;
        if (w3 > WEIGHT_THRESHOLD) {
            slotJoints[v * 4 + count] = joints[v * 4 + 3];
            slotWeights[v * 4 + count] = w3;
            count++;
        }
        slotCounts[v] = count;
    }
    return {
        slotJoints: slotJoints,
        slotWeights: slotWeights,
        slotCounts: slotCounts
    };
}

/**
 * L(P): apply the palette to every bind vertex with the legacy four weight
 * rule and return the concatenated xyz vector. Computed in double precision,
 * palette components may be float32 or float64 numbers.
 */
function applyPalette(positions, slots, vertexCount, palette, out) {
    var slotJoints = slots.slotJoints;
    var slotWeights = slots.slotWeights;
    var slotCounts = slots.slotCounts;
    var n = 0;
    for (var v = 0; v < vertexCount; v++) {
        var x = positions[v * 3];
        var y = positions[v * 3 + 1];
        var z = positions[v * 3 + 2];
        var ox = 0;
        var oy = 0;
        var oz = 0;
        var count = slotCounts[v];
        for (var s = 0; s < count; s++) {
            var joint = slotJoints[v * 4 + s];
            var w = slotWeights[v * 4 + s];
            var o = joint * 16;
            ox += w * (palette[o] * x + palette[o + 4] * y + palette[o + 8] * z + palette[o + 12]);
            oy += w * (palette[o + 1] * x + palette[o + 5] * y + palette[o + 9] * z + palette[o + 13]);
            oz += w * (palette[o + 2] * x + palette[o + 6] * y + palette[o + 10] * z + palette[o + 14]);
        }
        out[n++] = ox;
        out[n++] = oy;
        out[n++] = oz;
    }
    return out;
}

/**
 * Symmetric eigendecomposition with the cyclic Jacobi method. Deterministic,
 * which also pins down the basis of degenerate eigenspaces.
 * gram is an array of n Float64Array rows and is not modified.
 * Returns { values: Float64Array, vectors: Float64Array[] } where vectors[k]
 * is the eigenvector of values[k].
 */
function jacobiEigen(gram, n) {
    var a = [];
    var vectors = [];
    var i;
    var j;
    for (i = 0; i < n; i++) {
        a[i] = Float64Array.from(gram[i]);
        vectors[i] = new Float64Array(n);
        vectors[i][i] = 1;
    }
    var scale = 1;
    for (i = 0; i < n; i++) {
        scale = Math.max(scale, Math.abs(a[i][i]));
    }
    var stop = 1e-26 * scale * scale;
    for (var sweep = 0; sweep < 100; sweep++) {
        var off = 0;
        var p;
        var q;
        for (p = 0; p < n; p++) {
            for (q = p + 1; q < n; q++) {
                off += a[p][q] * a[p][q];
            }
        }
        if (off <= stop) {
            break;
        }
        for (p = 0; p < n - 1; p++) {
            for (q = p + 1; q < n; q++) {
                var apq = a[p][q];
                if (apq === 0) {
                    continue;
                }
                var tau = (a[q][q] - a[p][p]) / (2 * apq);
                var t = (tau >= 0 ? 1 : -1) / (Math.abs(tau) + Math.sqrt(tau * tau + 1));
                var c = 1 / Math.sqrt(1 + t * t);
                var s = t * c;
                var k;
                for (k = 0; k < n; k++) {
                    var akp = a[k][p];
                    var akq = a[k][q];
                    a[k][p] = c * akp - s * akq;
                    a[k][q] = s * akp + c * akq;
                }
                for (k = 0; k < n; k++) {
                    var apk = a[p][k];
                    var aqk = a[q][k];
                    a[p][k] = c * apk - s * aqk;
                    a[q][k] = s * apk + c * aqk;
                }
                for (k = 0; k < n; k++) {
                    var vkp = vectors[p][k];
                    var vkq = vectors[q][k];
                    vectors[p][k] = c * vkp - s * vkq;
                    vectors[q][k] = s * vkp + c * vkq;
                }
            }
        }
    }
    var values = new Float64Array(n);
    for (i = 0; i < n; i++) {
        values[i] = a[i][i];
    }
    return {
        values: values,
        vectors: vectors
    };
}

/**
 * Solve G c = rhs for the leading n x n principal submatrix of gram
 * (row major with the given stride) with a Cholesky factorization.
 * A tiny deterministic diagonal jitter is added only if the factorization
 * breaks down (numerically rank deficient quantized basis).
 */
function solveNormalEquations(gram, stride, rhs, n, out) {
    var jitter = 0;
    var attempt;
    var lower = new Float64Array(n * n);
    for (attempt = 0; attempt < 4; attempt++) {
        var ok = true;
        for (var i = 0; i < n && ok; i++) {
            for (var j = 0; j <= i; j++) {
                var sum = gram[i * stride + j] + (i === j ? jitter : 0);
                for (var k = 0; k < j; k++) {
                    sum -= lower[i * n + k] * lower[j * n + k];
                }
                if (i === j) {
                    if (sum <= 0) {
                        ok = false;
                        break;
                    }
                    lower[i * n + i] = Math.sqrt(sum);
                }
                else {
                    lower[i * n + j] = sum / lower[j * n + j];
                }
            }
        }
        if (ok) {
            break;
        }
        jitter = jitter === 0 ? 1e-9 : jitter * 16;
        lower.fill(0);
    }
    // Forward substitution L y = rhs.
    var y = new Float64Array(n);
    for (var r = 0; r < n; r++) {
        var acc = rhs[r];
        for (var c = 0; c < r; c++) {
            acc -= lower[r * n + c] * y[c];
        }
        y[r] = acc / lower[r * n + r];
    }
    // Back substitution L' c = y.
    for (var rr = n - 1; rr >= 0; rr--) {
        var acc2 = y[rr];
        for (var cc = rr + 1; cc < n; cc++) {
            acc2 -= lower[cc * n + rr] * out[cc];
        }
        out[rr] = acc2 / lower[rr * n + rr];
    }
    return out;
}

/**
 * @constructor clay.SkinPaletteCodec
 * @param {clay.Mesh} mesh Skinned mesh whose bind geometry defines the surface metric
 * @param {Float32Array[]} palettes 2 to 32 independent training palettes, each 16 * J
 *        column major world * inverseBind matrices in the mesh.joints slot order
 * @param {number} [maxRank=8] Maximum number of basis palettes, 1 to 8
 */
function SkinPaletteCodec(mesh, palettes, maxRank) {
    if (maxRank === undefined) {
        maxRank = MAX_RANK;
    }
    if (!isInteger(maxRank) || maxRank < 1 || maxRank > MAX_RANK) {
        fail('maxRank must be an integer between 1 and ' + MAX_RANK);
    }
    var bind = readBindMesh(mesh);
    if (!Array.isArray(palettes)
        || palettes.length < MIN_PALETTES
        || palettes.length > MAX_PALETTES
    ) {
        fail('palettes must be an array of ' + MIN_PALETTES + ' to ' + MAX_PALETTES + ' Float32Array');
    }
    for (var i = 0; i < palettes.length; i++) {
        validatePalette(palettes[i], bind.jointCount, 'palettes[' + i + ']');
        for (var k = i + 1; k < palettes.length; k++) {
            if (palettes[i] === palettes[k]) {
                fail('palettes must be independent arrays');
            }
        }
    }

    var jointCount = bind.jointCount;
    var matrixSize = jointCount * 16;
    var vertexCount = bind.vertexCount;
    var surfaceSize = vertexCount * 3;
    var frameCount = palettes.length;

    var positions = new Float64Array(bind.positions);
    var slots = buildSlots(bind.joints, bind.weights, vertexCount);

    // Training data is copied to double precision so later mutation of the
    // input arrays can not leak into the codec.
    var train = [];
    var mean = new Float64Array(matrixSize);
    for (var f = 0; f < frameCount; f++) {
        train[f] = Float64Array.from(palettes[f]);
        for (var e = 0; e < matrixSize; e++) {
            mean[e] += train[f][e];
        }
    }
    for (var e2 = 0; e2 < matrixSize; e2++) {
        mean[e2] /= frameCount;
    }

    // Surface metric: D_i = L(P_i) - L(M), G_ij = D_i . D_j.
    var surfaceMean = applyPalette(positions, slots, vertexCount, mean, new Float64Array(surfaceSize));
    var differences = [];
    for (var d = 0; d < frameCount; d++) {
        var surface = applyPalette(positions, slots, vertexCount, train[d], new Float64Array(surfaceSize));
        for (var s = 0; s < surfaceSize; s++) {
            surface[s] -= surfaceMean[s];
        }
        differences[d] = surface;
    }
    var gram = [];
    for (var gi = 0; gi < frameCount; gi++) {
        gram[gi] = new Float64Array(frameCount);
        for (var gj = 0; gj < frameCount; gj++) {
            var dot = 0;
            var di = differences[gi];
            var dj = differences[gj];
            for (var gk = 0; gk < surfaceSize; gk++) {
                dot += di[gk] * dj[gk];
            }
            gram[gi][gj] = dot;
        }
    }

    var eigen = jacobiEigen(gram, frameCount);
    var order = [];
    for (var o = 0; o < frameCount; o++) {
        order[o] = o;
    }
    order.sort(function (a, b) {
        return eigen.values[b] - eigen.values[a] || a - b;
    });
    var lambdaMax = eigen.values[order[0]];
    var keepThreshold = EIGENVALUE_KEEP * Math.max(1, lambdaMax);
    var limit = Math.min(maxRank, frameCount - 1);

    // Matrix basis B_k = sum_i u_ik (P_i - M) / sqrt(lambda_k). Directions
    // the mesh can not see have zero surface eigenvalue and never get here.
    var basisList = [];
    for (var mode = 0; mode < limit; mode++) {
        var lambda = eigen.values[order[mode]];
        if (!(lambda > keepThreshold)) {
            break;
        }
        var u = eigen.vectors[order[mode]];
        var invNorm = 1 / Math.sqrt(lambda);
        var basis = new Float64Array(matrixSize);
        for (var fi = 0; fi < frameCount; fi++) {
            var coeff = u[fi] * invNorm;
            if (coeff === 0) {
                continue;
            }
            var trainPalette = train[fi];
            for (var be = 0; be < matrixSize; be++) {
                basis[be] += coeff * (trainPalette[be] - mean[be]);
            }
        }
        basisList.push(basis);
    }
    var basisCount = basisList.length;

    // Everything the GPU and the projection see is quantized to float32.
    var meanF32 = Float32Array.from(mean);
    var basisF32 = [];
    for (var b = 0; b < basisCount; b++) {
        basisF32[b] = Float32Array.from(basisList[b]);
    }

    var pixels = new Float32Array(matrixSize * (basisCount + 1));
    pixels.set(meanF32, 0);
    for (var p2 = 0; p2 < basisCount; p2++) {
        pixels.set(basisF32[p2], matrixSize * (p2 + 1));
    }

    // Projection works on the quantized surface basis.
    var surfaceMeanQ = applyPalette(positions, slots, vertexCount, meanF32, new Float64Array(surfaceSize));
    var surfaceBasisQ = [];
    for (var q = 0; q < basisCount; q++) {
        surfaceBasisQ[q] = applyPalette(positions, slots, vertexCount, basisF32[q], new Float64Array(surfaceSize));
    }
    var gramQ = new Float64Array(basisCount * basisCount);
    for (var qa = 0; qa < basisCount; qa++) {
        for (var qb = 0; qb < basisCount; qb++) {
            var qdot = 0;
            var va = surfaceBasisQ[qa];
            var vb = surfaceBasisQ[qb];
            for (var qk = 0; qk < surfaceSize; qk++) {
                qdot += va[qk] * vb[qk];
            }
            gramQ[qa * basisCount + qb] = qdot;
        }
    }

    this._jointCount = jointCount;
    this._vertexCount = vertexCount;
    this._jointsMap = bind.jointsMap;
    this._skeletonJointCount = bind.skeletonJointCount;
    this._positionsF32 = bind.positions;
    this._jointsF32 = bind.joints;
    this._weightsF32 = bind.weights;

    this._positions = positions;
    this._slots = slots;
    this._meanF32 = meanF32;
    this._basisF32 = basisF32;
    this._surfaceMeanQ = surfaceMeanQ;
    this._surfaceBasisQ = surfaceBasisQ;
    this._gramQ = gramQ;
    this._basisCount = basisCount;

    this._texture = new Texture2D({
        width: jointCount * 4,
        height: basisCount + 1,
        pixels: pixels,
        type: Texture.FLOAT,
        format: Texture.RGBA,
        minFilter: Texture.NEAREST,
        magFilter: Texture.NEAREST,
        wrapS: Texture.CLAMP_TO_EDGE,
        wrapT: Texture.CLAMP_TO_EDGE,
        useMipmap: false,
        flipY: false
    });
}

SkinPaletteCodec.prototype = {

    constructor: SkinPaletteCodec,

    /**
     * Throw a RangeError if the given mesh can not share this codec.
     * @param {clay.Mesh} mesh
     * @private
     */
    _assertCompatible: function (mesh) {
        var bind = readBindMesh(mesh);
        if (bind.jointCount !== this._jointCount
            || bind.skeletonJointCount !== this._skeletonJointCount
            || bind.vertexCount !== this._vertexCount
        ) {
            fail('mesh is not compatible with this codec');
        }
        for (var i = 0; i < this._jointCount; i++) {
            if (bind.jointsMap[i] !== this._jointsMap[i]) {
                fail('mesh is not compatible with this codec');
            }
        }
        var pairs = [
            [bind.positions, this._positionsF32],
            [bind.joints, this._jointsF32],
            [bind.weights, this._weightsF32]
        ];
        for (var p = 0; p < pairs.length; p++) {
            var incoming = pairs[p][0];
            var captured = pairs[p][1];
            for (var e = 0; e < captured.length; e++) {
                if (incoming[e] !== captured[e]) {
                    fail('mesh is not compatible with this codec');
                }
            }
        }
    },

    /**
     * Project a current palette onto the basis. Tries every prefix
     * r = 0..basisCount and picks the first one whose conservative surface
     * error bound is within maxError. Falls back to the full palette when
     * no prefix qualifies.
     * @param {Float32Array} palette 16 * J column major matrices in mesh.joints slot order
     * @param {number} [maxError=1e-3] Allowed surface error in world units
     * @return {{rank: number, coefficients: Float32Array, palette: (Float64Array|Float32Array), error: number, errorBound: number, fallback: boolean}}
     */
    project: function (palette, maxError) {
        if (maxError === undefined) {
            maxError = 1e-3;
        }
        if (!isFiniteNumber(maxError) || maxError < 0) {
            fail('maxError must be a finite number >= 0');
        }
        validatePalette(palette, this._jointCount, 'palette');

        var jointCount = this._jointCount;
        var matrixSize = jointCount * 16;
        var vertexCount = this._vertexCount;
        var surfaceSize = vertexCount * 3;
        var basisCount = this._basisCount;
        var positions = this._positions;
        var slots = this._slots;
        var meanF32 = this._meanF32;
        var basisF32 = this._basisF32;

        var target = applyPalette(positions, slots, vertexCount, palette, new Float64Array(surfaceSize));
        var surfaceMeanQ = this._surfaceMeanQ;
        var rhs = new Float64Array(basisCount);
        for (var k = 0; k < basisCount; k++) {
            var basisSurface = this._surfaceBasisQ[k];
            var dot = 0;
            for (var s = 0; s < surfaceSize; s++) {
                dot += basisSurface[s] * (target[s] - surfaceMeanQ[s]);
            }
            rhs[k] = dot;
        }

        var coefficients = new Float64Array(basisCount);
        for (var rank = 0; rank <= basisCount; rank++) {
            var coeffF32;
            if (rank === 0) {
                coeffF32 = new Float32Array(0);
            }
            else {
                var solved = solveNormalEquations(this._gramQ, basisCount, rhs, rank, coefficients);
                coeffF32 = Float32Array.from(solved.subarray(0, rank));
            }
            // Rebuild the full palette from the quantized atlas and coefficients.
            var reconstructed = new Float64Array(matrixSize);
            for (var e = 0; e < matrixSize; e++) {
                var value = meanF32[e];
                for (var b = 0; b < rank; b++) {
                    value += coeffF32[b] * basisF32[b][e];
                }
                reconstructed[e] = value;
            }
            // Max per-vertex euclidean distance to the input palette.
            var approx = applyPalette(positions, slots, vertexCount, reconstructed, new Float64Array(surfaceSize));
            var error = 0;
            for (var v = 0; v < surfaceSize; v += 3) {
                var dx = target[v] - approx[v];
                var dy = target[v + 1] - approx[v + 1];
                var dz = target[v + 2] - approx[v + 2];
                error = Math.max(error, Math.sqrt(dx * dx + dy * dy + dz * dz));
            }
            // Bound the shader float32 accumulation: S is the largest per
            // vertex sum of absolute coordinate terms over xyz.
            var absMatrix = new Float64Array(matrixSize);
            for (var e2 = 0; e2 < matrixSize; e2++) {
                var absValue = Math.abs(palette[e2]) + Math.abs(meanF32[e2]);
                for (var b2 = 0; b2 < rank; b2++) {
                    absValue += Math.abs(coeffF32[b2] * basisF32[b2][e2]);
                }
                absMatrix[e2] = absValue;
            }
            var maxTermSum = 0;
            var slotJoints = slots.slotJoints;
            var slotWeights = slots.slotWeights;
            var slotCounts = slots.slotCounts;
            for (var vtx = 0; vtx < vertexCount; vtx++) {
                var px = Math.abs(positions[vtx * 3]);
                var py = Math.abs(positions[vtx * 3 + 1]);
                var pz = Math.abs(positions[vtx * 3 + 2]);
                var termSum = 0;
                var count = slotCounts[vtx];
                for (var sl = 0; sl < count; sl++) {
                    var w = slotWeights[vtx * 4 + sl];
                    var jo = slotJoints[vtx * 4 + sl] * 16;
                    for (var a = 0; a < 3; a++) {
                        termSum += w * (
                            absMatrix[jo + a] * px
                            + absMatrix[jo + 4 + a] * py
                            + absMatrix[jo + 8 + a] * pz
                            + absMatrix[jo + 12 + a]
                        );
                    }
                }
                maxTermSum = Math.max(maxTermSum, termSum);
            }
            var errorBound = error
                + FLOAT_ACCUMULATION_TERMS * FLOAT32_EPSILON * Math.max(1, maxTermSum);
            if (errorBound <= maxError) {
                return {
                    rank: rank,
                    coefficients: coeffF32,
                    palette: reconstructed,
                    error: error,
                    errorBound: errorBound,
                    fallback: false
                };
            }
        }

        return {
            rank: -1,
            coefficients: new Float32Array(0),
            palette: new Float32Array(palette),
            error: 0,
            errorBound: 0,
            fallback: true
        };
    }
};

if (Object.defineProperty) {
    /**
     * Number of basis palettes kept after training. 0 for a zero rank
     * training set (all poses identical).
     * @name clay.SkinPaletteCodec#basisCount
     * @type {number}
     * @readOnly
     */
    Object.defineProperty(SkinPaletteCodec.prototype, 'basisCount', {
        get: function () {
            return this._basisCount;
        }
    });
    /**
     * Read only RGBA float atlas. Width is 4 * J, height is 1 + basisCount.
     * Row 0 is the mean palette, the following rows are the basis palettes,
     * every joint takes four RGBA texels (one matrix column each).
     * @name clay.SkinPaletteCodec#texture
     * @type {clay.Texture2D}
     * @readOnly
     */
    Object.defineProperty(SkinPaletteCodec.prototype, 'texture', {
        get: function () {
            return this._texture;
        }
    });
}

export default SkinPaletteCodec;
