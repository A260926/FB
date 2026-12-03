'use strict';

/**
 * Stateful, per-frame look-at pose tracker.
 *
 * The stock {@link module:lookAt|lookAt} rebuilds the camera basis from the
 * supplied world up every frame. When the sight line (eye -> target) becomes
 * parallel to that up the cross product degenerates and the chosen branch of
 * the basis can jump by ~180 degrees, which reads as the picture spinning or
 * flipping when a turntable camera passes straight over the top.
 *
 * This tracker keeps the last successful frame's right/up/back basis and
 * carries it into the next frame with the shortest rotation that maps the
 * previous sight axis onto the new one. The camera forward (-z) therefore
 * stays exactly on target while the roll around the sight line is preserved.
 * An optional, non-collinear world up may then gently correct residual roll:
 * its projection onto the plane perpendicular to the new sight is used as the
 * target camera-up direction, and the per-frame rotation around the sight is
 * clamped to the caller-supplied radian budget.
 *
 * The emitted `view` and `inverseView` buffers use gl-mat4's column-major
 * layout and are built from one and the same right-handed orthonormal basis
 * (x = camera right, y = camera up, z = eye - target, i.e. the gl-mat4
 * lookAt z axis; camera forward is -z).
 *
 * @example
 * var mat = require('./index');
 * var createTrackedLookAt = require('./trackedLookAt');
 * var camera = createTrackedLookAt({ maxCorrection: 0.12 });
 * var view = mat.create(), invView = mat.create();
 * camera.update(view, invView, eye, target, [0, 1, 0]);
 * // later frames ...
 * camera.update(view, invView, eye2, target, [0, 1, 0], 0.12);
 *
 * @module trackedLookAt
 */

var createMat4 = require('./create');

// Cross-product length of two unit sight axes below this is treated as
// parallel/anti-parallel: the shortest-rotation axis is then undefined.
var PARALLEL_EPS = 1e-12;

// Length of the projected-up vector below this means the world up is
// collinear with the sight line and cannot orient the picture.
var UP_EPS = 1e-10;

// Fixed world coordinate axes used to bootstrap orientation when no previous
// frame exists and the supplied up cannot determine the picture direction.
var FALLBACK_AXES = [
  [1, 0, 0],
  [0, 1, 0],
  [0, 0, 1]
];

// The primary export is the stateful tracker factory, so
// `require('./trackedLookAt')({ maxCorrection: ... })` yields a camera with
// an `update(view, invView, eye, target, [up], [budget])` method. The
// explicit-state per-frame step is available as `trackedLookAt.step`.
module.exports = createTracker;
module.exports.createTracker = createTracker;
module.exports.createState = createState;
module.exports.step = trackedLookAt;

/**
 * Per-frame tracked look-at step with an explicit state object.
 *
 * `up` may be a vec3 (or any array-like of three finite numbers), `null`/
 * `undefined` for no world-up correction, or an options bag
 * `{ up: vec3, maxCorrection: number }`. `maxCorrection` is the per-frame
 * radian quota for the up correction (Infinity = no quota beyond the shortest
 * arc); it overrides the state default.
 *
 * Illegal input (non-finite eye/target/up, or eye coinciding with target)
 * returns `{ ok: false, reason }` without touching either output buffer or the
 * previous successful frame's state.
 *
 * @param {mat4} outView column-major view matrix to write
 * @param {mat4} outInvView column-major inverse view (camera->world) to write
 * @param {TrackedLookAtState} state tracker state from {@link createState}
 * @param {vec3} eye camera position
 * @param {vec3} target point the camera must look exactly at
 * @param {vec3|Object} [up] optional world up, or `{ up, maxCorrection }`
 * @param {number} [maxCorrection] per-frame correction quota in radians
 * @returns {Object} result info (`ok`, `frame`, `carry`, `correction`, `basis`)
 */
function trackedLookAt(outView, outInvView, state, eye, target, up, maxCorrection) {
    if (!state || typeof state !== 'object') {
        return failure('bad-state');
    }
    if (!isFiniteVec3(eye) || !isFiniteVec3(target)) {
        return failure('bad-eye-target');
    }

    var upVec = null;
    var budget = typeof state.defaultBudget === 'number' ? state.defaultBudget : Infinity;
    if (typeof maxCorrection === 'number') {
        budget = maxCorrection;
    }
    if (up !== undefined && up !== null) {
        if (typeof up === 'object' && typeof up[0] !== 'number') {
            // Options bag: { up: [...], maxCorrection: rad }
            var options = up;
            if (options.up !== undefined && options.up !== null) {
                upVec = options.up;
            }
            if (typeof options.maxCorrection === 'number') {
                budget = options.maxCorrection;
            }
        } else {
            upVec = up;
        }
    }
    if (upVec !== null && !isFiniteVec3(upVec)) {
        return failure('bad-up');
    }
    if (typeof budget !== 'number' || Number.isNaN(budget) || budget < 0) {
        budget = 0;
    }

    if (!outView || typeof outView.length !== 'number' || outView.length < 16) {
        outView = createMat4();
    }
    if (!outInvView || typeof outInvView.length !== 'number' || outInvView.length < 16) {
        outInvView = createMat4();
    }

    // New sight/back axis z = normalize(eye - target), identical in meaning to
    // the z axis gl-mat4's lookAt builds. Camera forward is -z and thus points
    // exactly from eye to target.
    var zx = eye[0] - target[0];
    var zy = eye[1] - target[1];
    var zz = eye[2] - target[2];
    var zLength = Math.sqrt(zx * zx + zy * zy + zz * zz);
    if (!(zLength > 0) || !isFinite(zLength)) {
        // eye and target coincide (or the delta is non-finite): keep the last
        // successful buffers and state untouched.
        return failure('eye-target-coincident');
    }
    var z = [zx / zLength, zy / zLength, zz / zLength];

    var x;
    var y;
    var carry;
    var correction;

    if (!state.has) {
        // ---- First successful frame: bootstrap a deterministic basis ----
        var referenceUp = null;
        var upUnit = null;

        if (upVec !== null) {
            var upLength0 = vecLength(upVec);
            if (!(upLength0 > 0)) {
                return failure('bad-up');
            }
            upUnit = [upVec[0] / upLength0, upVec[1] / upLength0, upVec[2] / upLength0];
            var upDotZ0 = dot3(upUnit, z);
            var projectedLength0 = Math.sqrt(Math.max(0, 1 - upDotZ0 * upDotZ0));
            if (projectedLength0 > UP_EPS) {
                referenceUp = upUnit;
            }
        }

        var fallbackAxis = null;
        if (referenceUp === null) {
            // Up missing or collinear with the sight: start from the fixed
            // world coordinate axis with the smallest |axis . z|, i.e. the
            // axis most perpendicular to the sight.
            fallbackAxis = FALLBACK_AXES[0];
            var bestAbsDot = Math.abs(dot3(fallbackAxis, z));
            for (var axisIndex = 1; axisIndex < FALLBACK_AXES.length; axisIndex++) {
                var candidate = FALLBACK_AXES[axisIndex];
                var candidateAbsDot = Math.abs(dot3(candidate, z));
                if (candidateAbsDot < bestAbsDot) {
                    fallbackAxis = candidate;
                    bestAbsDot = candidateAbsDot;
                }
            }
            referenceUp = fallbackAxis;
        }

        // Same Gram-Schmidt construction as gl-mat4 lookAt:
        // x = normalize(up x z), y = z x x.
        var firstX = cross3(referenceUp, z);
        var firstXLength = vecLength(firstX);
        if (!(firstXLength > 0)) {
            // Cannot happen for the fallback axes, but stay atomic regardless.
            return failure('undefined-basis');
        }
        x = [firstX[0] / firstXLength, firstX[1] / firstXLength, firstX[2] / firstXLength];
        y = normalize3(cross3(z, x));

        carry = { mode: 'initial', angle: 0, axis: null };
        correction = {
            skipped: 'initial',
            requested: 0,
            applied: 0,
            angle: 0,
            capped: false,
            budget: budget
        };
    } else {
        // ---- Carry the previous basis with the shortest sight rotation ----
        var zOld = state.z;
        var sightDot = dot3(zOld, z);
        var sightCross = cross3(zOld, z);
        var sightCrossLength = vecLength(sightCross);

        var carriedX;
        var carryAxis = null;
        var carryAngle;
        var carryMode;

        if (sightCrossLength > PARALLEL_EPS) {
            // Shortest-arc rotation taking zOld onto z.
            carryAxis = [
                sightCross[0] / sightCrossLength,
                sightCross[1] / sightCrossLength,
                sightCross[2] / sightCrossLength
            ];
            carryAngle = Math.acos(clamp(sightDot, -1, 1));
            carriedX = rotateAxisAngle(state.x, carryAxis, carryAngle);
            carryMode = 'minimal';
        } else if (sightDot < 0) {
            // Exactly opposite sights: the shortest rotation is a half turn but
            // its axis is free. Use the previous frame's camera up axis so the
            // horizon direction survives the reversal.
            carryAxis = [state.y[0], state.y[1], state.y[2]];
            carryAngle = Math.PI;
            carriedX = rotateAxisAngle(state.x, carryAxis, Math.PI);
            carryMode = 'reverse-halfturn';
        } else {
            // Same sight direction: nothing to rotate.
            carryAngle = 0;
            carriedX = [state.x[0], state.x[1], state.x[2]];
            carryMode = 'identity';
        }

        // Rebuild y = z x x from the carried right axis; this is exactly the
        // rotated old up (because yOld = zOld x xOld and rotations preserve
        // cross products) and re-enforces the orthonormal right-handed basis.
        x = carriedX;
        y = normalize3(cross3(z, x));

        carry = { mode: carryMode, angle: carryAngle, axis: carryAxis };

        // ---- Optional world-up correction around the new sight line ----
        correction = {
            skipped: null,
            requested: 0,
            applied: 0,
            angle: 0,
            capped: false,
            budget: budget
        };

        if (upVec === null) {
            correction.skipped = 'no-up';
        } else {
            var upLength = vecLength(upVec);
            if (!(upLength > 0)) {
                return failure('bad-up');
            }
            var upUnit = [upVec[0] / upLength, upVec[1] / upLength, upVec[2] / upLength];
            var upDotZ = dot3(upUnit, z);

            // Project the world up onto the plane orthogonal to the sight.
            var projectedUp = [
                upUnit[0] - upDotZ * z[0],
                upUnit[1] - upDotZ * z[1],
                upUnit[2] - upDotZ * z[2]
            ];
            var projectedLength = vecLength(projectedUp);

            if (projectedLength <= UP_EPS) {
                // World up is collinear with the current sight (the camera is
                // on the pole): skip correction this frame. Once the sight
                // moves slightly off the pole the projection becomes usable
                // again and recovery resumes under the per-frame quota.
                correction.skipped = 'collinear';
            } else {
                var targetUp = [
                    projectedUp[0] / projectedLength,
                    projectedUp[1] / projectedLength,
                    projectedUp[2] / projectedLength
                ];

                // Signed shortest angle from the carried camera up to the
                // projected world up, measured around the sight axis z.
                var cosine = clamp(dot3(y, targetUp), -1, 1);
                var sine = dot3(cross3(y, targetUp), z);
                var requested = Math.atan2(sine, cosine);

                correction.requested = Math.abs(requested);
                var applied = requested;
                if (Math.abs(requested) > budget) {
                    applied = (requested < 0 ? -1 : 1) * budget;
                    correction.capped = true;
                }
                correction.applied = applied;
                correction.angle = Math.abs(applied);

                if (applied !== 0) {
                    x = rotateAxisAngle(x, z, applied);
                    y = normalize3(cross3(z, x));
                }
            }
        }
    }

    // ---- Commit: write both buffers, then advance the saved frame ----
    writeViewMatrix(outView, x, y, z, eye);
    writeInverseViewMatrix(outInvView, x, y, z, eye);

    state.has = true;
    state.frame += 1;
    state.x = [x[0], x[1], x[2]];
    state.y = [y[0], y[1], y[2]];
    state.z = [z[0], z[1], z[2]];

    var info = {
        ok: true,
        frame: state.frame,
        carry: carry,
        correction: correction,
        basis: {
            x: [state.x[0], state.x[1], state.x[2]],
            y: [state.y[0], state.y[1], state.y[2]],
            z: [state.z[0], state.z[1], state.z[2]]
        },
        view: outView,
        inverseView: outInvView
    };
    state.lastInfo = info;
    return info;
}

/**
 * Creates an explicit tracker state object.
 *
 * @param {Object} [options]
 * @param {number} [options.maxCorrection=Infinity] default per-frame radian
 *        quota for the world-up correction; a per-call argument overrides it
 * @returns {TrackedLookAtState}
 */
function createState(options) {
    options = options || {};
    var budget = options.maxCorrection;
    if (budget === undefined || typeof budget !== 'number' || Number.isNaN(budget) || budget < 0) {
        budget = Infinity;
    }
    return {
        has: false,
        frame: 0,
        x: [1, 0, 0],
        y: [0, 1, 0],
        z: [0, 0, 1],
        defaultBudget: budget,
        lastInfo: null
    };
}

/**
 * Creates a convenience stateful camera tracker.
 *
 * @param {Object} [options] same as {@link createState}
 * @returns {TrackedCamera}
 */
function createTracker(options) {
    var state = createState(options);
    var tracker = {
        state: state,
        /**
         * Runs one frame and writes the two column-major matrices.
         * @returns {Object} result info as returned by {@link trackedLookAt}
         */
        update: function (outView, outInvView, eye, target, up, maxCorrection) {
            return trackedLookAt(outView, outInvView, state, eye, target, up, maxCorrection);
        },
        /** Clears the last successful frame; the next update bootstraps again. */
        reset: function () {
            state.has = false;
            state.frame = 0;
            state.x = [1, 0, 0];
            state.y = [0, 1, 0];
            state.z = [0, 0, 1];
            state.lastInfo = null;
            return tracker;
        }
    };
    return tracker;
}

// ---------------------------------------------------------------------------
// vec3 / mat4 helpers (dependency-free, column-major gl-mat4 layout)
// ---------------------------------------------------------------------------

function failure(reason) {
    return { ok: false, reason: reason };
}

function isFiniteVec3(v) {
    return !!v && typeof v.length === 'number' && v.length >= 3 &&
        typeof v[0] === 'number' && isFinite(v[0]) &&
        typeof v[1] === 'number' && isFinite(v[1]) &&
        typeof v[2] === 'number' && isFinite(v[2]);
}

function dot3(a, b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

function cross3(a, b) {
    return [
        a[1] * b[2] - a[2] * b[1],
        a[2] * b[0] - a[0] * b[2],
        a[0] * b[1] - a[1] * b[0]
    ];
}

function vecLength(a) {
    return Math.sqrt(dot3(a, a));
}

function normalize3(a) {
    var length = vecLength(a);
    return [a[0] / length, a[1] / length, a[2] / length];
}

function clamp(value, min, max) {
    return value < min ? min : (value > max ? max : value);
}

/** Rodrigues rotation of v around a unit axis by angle (radians). */
function rotateAxisAngle(v, axis, angle) {
    var cosine = Math.cos(angle);
    var sine = Math.sin(angle);
    var axisCrossV = cross3(axis, v);
    var axisDotV = dot3(axis, v);
    var oneMinusCosine = 1 - cosine;
    return [
        v[0] * cosine + axisCrossV[0] * sine + axis[0] * axisDotV * oneMinusCosine,
        v[1] * cosine + axisCrossV[1] * sine + axis[1] * axisDotV * oneMinusCosine,
        v[2] * cosine + axisCrossV[2] * sine + axis[2] * axisDotV * oneMinusCosine
    ];
}

/**
 * Writes the gl-mat4 lookAt view matrix from the shared basis:
 * rows of the rotation block are x, y, z (camera axes in world space).
 */
function writeViewMatrix(out, x, y, z, eye) {
    out[0] = x[0];
    out[1] = y[0];
    out[2] = z[0];
    out[3] = 0;

    out[4] = x[1];
    out[5] = y[1];
    out[6] = z[1];
    out[7] = 0;

    out[8] = x[2];
    out[9] = y[2];
    out[10] = z[2];
    out[11] = 0;

    out[12] = -(x[0] * eye[0] + x[1] * eye[1] + x[2] * eye[2]);
    out[13] = -(y[0] * eye[0] + y[1] * eye[1] + y[2] * eye[2]);
    out[14] = -(z[0] * eye[0] + z[1] * eye[1] + z[2] * eye[2]);
    out[15] = 1;
    return out;
}

/**
 * Writes the inverse view (camera-to-world) matrix from the same basis:
 * columns of the rotation block are x, y, z and the translation is eye.
 */
function writeInverseViewMatrix(out, x, y, z, eye) {
    out[0] = x[0];
    out[1] = x[1];
    out[2] = x[2];
    out[3] = 0;

    out[4] = y[0];
    out[5] = y[1];
    out[6] = y[2];
    out[7] = 0;

    out[8] = z[0];
    out[9] = z[1];
    out[10] = z[2];
    out[11] = 0;

    out[12] = eye[0];
    out[13] = eye[1];
    out[14] = eye[2];
    out[15] = 1;
    return out;
}
