/**
 * Value groups for noUiSlider.
 *
 * A value group is a set of consecutive handles whose pairwise value
 * differences are kept exactly constant: when any member of the group is
 * moved (drag, tap, keyboard or the API), the whole group translates by one
 * common value delta. Because the slider range may be divided into segments
 * with different steps, the common delta has to land every member on a legal
 * step of the segment it ends up in, while also respecting the range,
 * padding and the margin/limit towards handles outside the group.
 *
 * This module computes those common deltas with exact integer arithmetic.
 * The amount of work depends on the number of range segments and group
 * members only; it never grows with the number of integers or steps inside
 * the range, so value spans up to 10^12 (and beyond, within safe integer
 * limits) are supported.
 */
"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.ValueGroupConstraint = exports.GROUP_EPSILON = void 0;
exports.isSafeIntegerValue = isSafeIntegerValue;
exports.parseValueGroups = parseValueGroups;
exports.validateGroupSegments = validateGroupSegments;
// Tolerance used when comparing value differences.
exports.GROUP_EPSILON = 1e-7;
// Segment steps are combined with exact integer arithmetic (CRT). Keeping
// their least common multiple below 2^52 guarantees every intermediate of
// the solver stays a safe integer.
var MAX_STEP_LCM = 4503599627370496; // 2^52
function isNumeric(value) {
    return typeof value === "number" && !isNaN(value) && isFinite(value);
}
function isSafeIntegerValue(value) {
    return isNumeric(value) && Math.floor(value) === value && Math.abs(value) <= 9007199254740991;
}
// a mod m, always in [0, m)
function imod(a, m) {
    return ((a % m) + m) % m;
}
function igcd(a, b) {
    a = Math.abs(a);
    b = Math.abs(b);
    while (b) {
        var t = a % b;
        a = b;
        b = t;
    }
    return a;
}
// floor(a / b) for safe integers, guarded against float division rounding.
function ifloorDiv(a, b) {
    var q = Math.floor(a / b);
    while (q * b > a) {
        q--;
    }
    while ((q + 1) * b <= a) {
        q++;
    }
    return q;
}
function iceilDiv(a, b) {
    return -ifloorDiv(-a, b);
}
// (a * b) mod m, exact for 0 <= a, b < m <= 2^52.
function mulmod(a, b, m) {
    var result = 0;
    a = imod(a, m);
    while (b > 0) {
        if (b % 2 === 1) {
            result += a;
            if (result >= m) {
                result -= m;
            }
        }
        a += a;
        if (a >= m) {
            a -= m;
        }
        b = Math.floor(b / 2);
    }
    return result;
}
// Modular inverse of a mod m (a and m coprime), exact for m <= 2^52.
function modInverse(a, m) {
    if (m === 1) {
        return 0;
    }
    var oldR = imod(a, m);
    var r = m;
    var oldS = 1;
    var s = 0;
    while (r !== 0) {
        var q = ifloorDiv(oldR, r);
        var nextR = oldR - q * r;
        var nextS = imod(oldS - mulmod(q, s, m), m);
        oldR = r;
        r = nextR;
        oldS = s;
        s = nextS;
    }
    return oldR === 1 ? oldS : null;
}
// Combine d === A (mod P) with d === a (mod p). Returns [A', P'] with
// P' = lcm(P, p), or null when the congruences are inconsistent.
function combineCongruences(A, P, a, p) {
    var g = igcd(P, p);
    if (imod(a - A, g) !== 0) {
        return null;
    }
    var m2 = p / g;
    if (m2 === 1) {
        return [A, P];
    }
    var inverse = modInverse(imod(P / g, m2), m2);
    if (inverse === null) {
        return null;
    }
    var t0 = mulmod(imod((a - A) / g, m2), inverse, m2);
    var combinedA = A + P * t0;
    var combinedP = P * m2;
    // Verify the result exactly; declare the combination infeasible rather
    // than ever returning a wrong delta.
    if (imod(combinedA - a, p) !== 0 || imod(combinedA - A, P) !== 0) {
        return null;
    }
    return [combinedA, combinedP];
}
/**
 * Validate the structure of the `valueGroups` option: a non-empty list of
 * groups, each listing at least two handle indexes that form an ascending
 * run of consecutive indexes. Groups must not overlap. Returns normalized
 * copies.
 */
function parseValueGroups(entry, handleCount) {
    if (!Array.isArray(entry) || !entry.length) {
        throw new Error("noUiSlider: 'valueGroups' must be a non-empty array of handle index groups.");
    }
    var used = {};
    return entry.map(function (group) {
        if (!Array.isArray(group) || group.length < 2) {
            throw new Error("noUiSlider: every 'valueGroups' entry must list at least two handle indexes.");
        }
        var normalized = group.map(function (index) {
            if (!isSafeIntegerValue(index) || index < 0 || index >= handleCount) {
                throw new Error("noUiSlider: 'valueGroups' contains invalid handle index " + index + ".");
            }
            return index;
        });
        for (var i = 1; i < normalized.length; i++) {
            if (normalized[i] !== normalized[i - 1] + 1) {
                throw new Error("noUiSlider: 'valueGroups' entries must be ascending runs of consecutive handle indexes.");
            }
        }
        normalized.forEach(function (index) {
            if (used[index]) {
                throw new Error("noUiSlider: 'valueGroups' entries must not overlap.");
            }
            used[index] = true;
        });
        return normalized;
    });
}
/**
 * Validate range segments for group mode: all breakpoints must be safe
 * integers, every non-max segment must carry an explicit positive integer
 * step, any provided step must be a positive safe integer, and the least
 * common multiple of all steps must stay exactly representable.
 */
function validateGroupSegments(segments, explicitSteps) {
    var lcm = 1;
    for (var i = 0; i < segments.length; i++) {
        var segment = segments[i];
        if (!isSafeIntegerValue(segment.start) || !isSafeIntegerValue(segment.end)) {
            throw new Error("noUiSlider: 'range' values must be safe integers when 'valueGroups' is used.");
        }
        var isMaxSegment = i === segments.length - 1;
        if (!isMaxSegment && !explicitSteps[i]) {
            throw new Error("noUiSlider: every non-max segment needs an explicit positive integer step when 'valueGroups' is used.");
        }
        if (segment.step !== false) {
            if (!isSafeIntegerValue(segment.step) || segment.step <= 0) {
                throw new Error("noUiSlider: segment steps must be positive safe integers when 'valueGroups' is used.");
            }
            var divisor = igcd(lcm, segment.step);
            if ((lcm / divisor) * segment.step > MAX_STEP_LCM) {
                throw new Error("noUiSlider: segment steps are too large to combine when 'valueGroups' is used.");
            }
            lcm = (lcm / divisor) * segment.step;
        }
    }
}
/**
 * Reusable group constraint solver. Built from the slider spectrum segment
 * data, the group definitions and the (value space) margin/limit/padding
 * options. All query methods take the current complete value array.
 */
var ValueGroupConstraint = /** @class */ (function () {
    function ValueGroupConstraint(segments, groups, handleCount, config) {
        var _this = this;
        this.segments = segments;
        this.groups = groups.map(function (group) {
            return group.slice();
        });
        this.handleCount = handleCount;
        this.margin = config.margin;
        this.limit = config.limit;
        this.padding = config.padding;
        this.minValue = segments[0].start;
        this.maxValue = segments[segments.length - 1].end;
        // The range maximum is always a legal landing value, even when it is
        // not an exact multiple of the last segment's step.
        this.latticeSegments = segments.concat([{ start: this.maxValue, end: this.maxValue, step: 1 }]);
        this.handleGroup = [];
        for (var handle = 0; handle < handleCount; handle++) {
            this.handleGroup.push(null);
        }
        this.groups.forEach(function (group, groupIndex) {
            group.forEach(function (handle) {
                _this.handleGroup[handle] = groupIndex;
            });
        });
    }
    ValueGroupConstraint.prototype.getGroups = function () {
        return this.groups.map(function (group) {
            return group.slice();
        });
    };
    ValueGroupConstraint.prototype.isGrouped = function (handleNumber) {
        return this.handleGroup[handleNumber] !== null;
    };
    // The group (member handle indexes) a handle belongs to, or null.
    ValueGroupConstraint.prototype.groupOf = function (handleNumber) {
        var groupIndex = this.handleGroup[handleNumber];
        return groupIndex === null ? null : this.groups[groupIndex].slice();
    };
    ValueGroupConstraint.prototype.segmentOf = function (value) {
        for (var i = 0; i < this.segments.length; i++) {
            if (value <= this.segments[i].end) {
                return this.segments[i];
            }
        }
        return this.segments[this.segments.length - 1];
    };
    // Whether a value is recognized as legal: in range and either a range
    // breakpoint, the range maximum, any value in an unstepped segment, or
    // an exact multiple of the step of its segment.
    ValueGroupConstraint.prototype.isLegalValue = function (value) {
        if (!isNumeric(value) || value < this.minValue || value > this.maxValue) {
            return false;
        }
        for (var i = 0; i < this.segments.length; i++) {
            if (value === this.segments[i].start) {
                return true;
            }
        }
        if (value === this.maxValue) {
            return true;
        }
        var segment = this.segmentOf(value);
        if (segment.step === false) {
            return true;
        }
        return isSafeIntegerValue(value) && imod(value - segment.start, segment.step) === 0;
    };
    // Snap a (slightly float-noised) legal value back to its exact lattice
    // point. Values inside unstepped segments are returned unchanged.
    ValueGroupConstraint.prototype.canonicalize = function (value) {
        if (!isNumeric(value)) {
            return value;
        }
        if (value <= this.minValue) {
            return this.minValue;
        }
        if (value >= this.maxValue) {
            return this.maxValue;
        }
        var best = this.minValue;
        var bestDistance = Infinity;
        for (var i = 0; i < this.segments.length; i++) {
            var segment = this.segments[i];
            if (segment.step === false) {
                if (value >= segment.start && value <= segment.end) {
                    return value;
                }
                continue;
            }
            var candidate = segment.start + Math.round((value - segment.start) / segment.step) * segment.step;
            candidate = Math.min(Math.max(candidate, segment.start), segment.end);
            var distance = Math.abs(candidate - value);
            if (distance < bestDistance) {
                bestDistance = distance;
                best = candidate;
            }
        }
        return best;
    };
    // Whether a complete value state is legal: every value legal, handles
    // ordered, margin/limit satisfied between handles that are not in the
    // same group, and padding satisfied at the edges.
    ValueGroupConstraint.prototype.validateState = function (values) {
        if (values.length !== this.handleCount) {
            return false;
        }
        for (var handle = 0; handle < this.handleCount; handle++) {
            if (!this.isLegalValue(values[handle])) {
                return false;
            }
        }
        for (var handle = 0; handle < this.handleCount - 1; handle++) {
            var gap = values[handle + 1] - values[handle];
            if (gap < -exports.GROUP_EPSILON) {
                return false;
            }
            var sameGroup = this.handleGroup[handle] !== null && this.handleGroup[handle] === this.handleGroup[handle + 1];
            if (!sameGroup) {
                if (this.margin !== null && gap < this.margin - exports.GROUP_EPSILON) {
                    return false;
                }
                if (this.limit !== null && gap > this.limit + exports.GROUP_EPSILON) {
                    return false;
                }
            }
        }
        if (this.padding !== null) {
            if (values[0] < this.minValue + this.padding[0] - exports.GROUP_EPSILON) {
                return false;
            }
            if (values[this.handleCount - 1] > this.maxValue - this.padding[1] + exports.GROUP_EPSILON) {
                return false;
            }
        }
        return true;
    };
    // The interval of deltas every group member may apply, from the range,
    // padding and margin/limit towards handles outside the group.
    ValueGroupConstraint.prototype.deltaInterval = function (values, members) {
        var lo = -Infinity;
        var hi = Infinity;
        for (var k = 0; k < members.length; k++) {
            var member = members[k];
            var value = values[member];
            lo = Math.max(lo, this.minValue - value);
            hi = Math.min(hi, this.maxValue - value);
            if (this.padding !== null) {
                if (member === 0) {
                    lo = Math.max(lo, this.minValue + this.padding[0] - value);
                }
                if (member === this.handleCount - 1) {
                    hi = Math.min(hi, this.maxValue - this.padding[1] - value);
                }
            }
        }
        var first = members[0];
        var last = members[members.length - 1];
        if (first > 0) {
            var neighbor = this.canonicalize(values[first - 1]);
            if (this.margin !== null) {
                lo = Math.max(lo, neighbor + this.margin - values[first]);
            }
            if (this.limit !== null) {
                hi = Math.min(hi, neighbor + this.limit - values[first]);
            }
        }
        if (last < this.handleCount - 1) {
            var neighbor = this.canonicalize(values[last + 1]);
            if (this.margin !== null) {
                hi = Math.min(hi, neighbor - this.margin - values[last]);
            }
            if (this.limit !== null) {
                lo = Math.max(lo, neighbor - this.limit - values[last]);
            }
        }
        return [lo, hi];
    };
    // Enumerate the legal delta sets for every monotone assignment of group
    // members to range segments. The number of assignments depends on the
    // segment and member counts only.
    ValueGroupConstraint.prototype.enumerateVectors = function (members, values, lo, hi) {
        var _this = this;
        var vectors = [];
        var assignment = [];
        var recurse = function (memberIndex, minSegment) {
            if (memberIndex === members.length) {
                _this.buildVector(members, values, assignment, lo, hi, vectors);
                return;
            }
            for (var segment = minSegment; segment < _this.latticeSegments.length; segment++) {
                assignment[memberIndex] = segment;
                recurse(memberIndex + 1, segment);
            }
        };
        recurse(0, 0);
        return vectors;
    };
    ValueGroupConstraint.prototype.buildVector = function (members, values, assignment, lo, hi, out) {
        var vectorLo = lo;
        var vectorHi = hi;
        var a = 0;
        var p = 1;
        var stepped = false;
        for (var k = 0; k < members.length; k++) {
            var segment = this.latticeSegments[assignment[k]];
            var value = values[members[k]];
            vectorLo = Math.max(vectorLo, segment.start - value);
            vectorHi = Math.min(vectorHi, segment.end - value);
            if (vectorLo > vectorHi) {
                return;
            }
            if (segment.step !== false) {
                stepped = true;
                var combined = combineCongruences(a, p, imod(segment.start - value, segment.step), segment.step);
                if (combined === null) {
                    return;
                }
                a = combined[0];
                p = combined[1];
            }
        }
        out.push({ a: a, p: p, lo: vectorLo, hi: vectorHi, continuous: !stepped });
    };
    /**
     * The common legal delta closest to `requestedDelta` without exceeding
     * it in the requested direction, or null when there is none. Used for
     * drag, tap and setHandle.
     */
    ValueGroupConstraint.prototype.solveDelta = function (values, handleNumber, requestedDelta) {
        var group = this.groupOf(handleNumber);
        if (group === null || !isNumeric(requestedDelta) || requestedDelta === 0) {
            return null;
        }
        var direction = requestedDelta > 0 ? 1 : -1;
        var amount = Math.abs(requestedDelta);
        var interval = this.deltaInterval(values, group);
        if (interval[0] > interval[1]) {
            return null;
        }
        var vectors = this.enumerateVectors(group, values, interval[0], interval[1]);
        var best = null;
        for (var i = 0; i < vectors.length; i++) {
            var vector = vectors[i];
            var candidate = null;
            if (vector.continuous) {
                if (direction > 0) {
                    candidate = Math.min(vector.hi, amount);
                    if (candidate < vector.lo || candidate <= 0) {
                        candidate = null;
                    }
                }
                else {
                    candidate = Math.max(vector.lo, -amount);
                    if (candidate > vector.hi || candidate >= 0) {
                        candidate = null;
                    }
                }
            }
            else if (direction > 0) {
                candidate = vector.a + ifloorDiv(Math.min(vector.hi, amount) - vector.a, vector.p) * vector.p;
                if (candidate < Math.max(vector.lo, 1)) {
                    candidate = null;
                }
            }
            else {
                candidate = vector.a + iceilDiv(Math.max(vector.lo, -amount) - vector.a, vector.p) * vector.p;
                if (candidate > Math.min(vector.hi, -1)) {
                    candidate = null;
                }
            }
            if (candidate !== null && (best === null || (direction > 0 ? candidate > best : candidate < best))) {
                best = candidate;
            }
        }
        return best;
    };
    /**
     * The `count`-th common legal position away from zero in a direction
     * (1 = up, -1 = down), or null when there are fewer. Used for keyboard
     * movement, where `count` is 1 for arrow keys and the page multiplier
     * for PageUp/PageDown.
     */
    ValueGroupConstraint.prototype.stepDelta = function (values, handleNumber, direction, count) {
        var group = this.groupOf(handleNumber);
        var steps = Math.floor(count);
        if (group === null || steps < 1) {
            return null;
        }
        var interval = this.deltaInterval(values, group);
        if (interval[0] > interval[1]) {
            return null;
        }
        var vectors = this.enumerateVectors(group, values, interval[0], interval[1]);
        // One cursor per vector, walking legal deltas away from zero. In
        // unstepped segments the keyboard moves by one value unit.
        var cursors = [];
        for (var i = 0; i < vectors.length; i++) {
            var vector = vectors[i];
            var p = vector.continuous ? 1 : vector.p;
            var a = vector.continuous ? 0 : vector.a;
            if (direction > 0) {
                var first = a + iceilDiv(Math.max(vector.lo, 1) - a, p) * p;
                if (first <= vector.hi) {
                    cursors.push({ value: first, step: p, end: vector.hi });
                }
            }
            else {
                var first = a + ifloorDiv(Math.min(vector.hi, -1) - a, p) * p;
                if (first >= vector.lo) {
                    cursors.push({ value: first, step: -p, end: vector.lo });
                }
            }
        }
        var emitted = 0;
        var last = null;
        while (emitted < steps) {
            var bestIndex = -1;
            for (var i = 0; i < cursors.length; i++) {
                if (bestIndex === -1 ||
                    (direction > 0
                        ? cursors[i].value < cursors[bestIndex].value
                        : cursors[i].value > cursors[bestIndex].value)) {
                    bestIndex = i;
                }
            }
            if (bestIndex === -1) {
                return null;
            }
            var value = cursors[bestIndex].value;
            var remaining = [];
            for (var i = 0; i < cursors.length; i++) {
                var cursor = cursors[i];
                if (cursor.value === value) {
                    var next = cursor.value + cursor.step;
                    if (direction > 0 ? next <= cursor.end : next >= cursor.end) {
                        remaining.push({ value: next, step: cursor.step, end: cursor.end });
                    }
                }
                else {
                    remaining.push(cursor);
                }
            }
            cursors = remaining;
            emitted++;
            last = value;
        }
        return last;
    };
    /**
     * The farthest common legal delta in a direction (1 = up, -1 = down),
     * or null when the group cannot move. Used for Home/End keys.
     */
    ValueGroupConstraint.prototype.extremeDelta = function (values, handleNumber, direction) {
        var group = this.groupOf(handleNumber);
        if (group === null) {
            return null;
        }
        var interval = this.deltaInterval(values, group);
        if (interval[0] > interval[1]) {
            return null;
        }
        var vectors = this.enumerateVectors(group, values, interval[0], interval[1]);
        var best = null;
        for (var i = 0; i < vectors.length; i++) {
            var vector = vectors[i];
            var candidate = void 0;
            if (direction > 0) {
                candidate = vector.continuous
                    ? vector.hi
                    : vector.a + ifloorDiv(vector.hi - vector.a, vector.p) * vector.p;
                if (candidate < vector.lo) {
                    continue;
                }
                if (best === null || candidate > best) {
                    best = candidate;
                }
            }
            else {
                candidate = vector.continuous
                    ? vector.lo
                    : vector.a + iceilDiv(vector.lo - vector.a, vector.p) * vector.p;
                if (candidate > vector.hi) {
                    continue;
                }
                if (best === null || candidate < best) {
                    best = candidate;
                }
            }
        }
        if (best === null || (direction > 0 ? best <= 0 : best >= 0)) {
            return null;
        }
        return best;
    };
    return ValueGroupConstraint;
}());
exports.ValueGroupConstraint = ValueGroupConstraint;
