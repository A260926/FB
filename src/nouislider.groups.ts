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

// Tolerance used when comparing value differences.
export const GROUP_EPSILON = 1e-7;

// Segment steps are combined with exact integer arithmetic (CRT). Keeping
// their least common multiple below 2^52 guarantees every intermediate of
// the solver stays a safe integer.
const MAX_STEP_LCM = 4503599627370496; // 2^52

export interface GroupSegment {
    start: number;
    end: number;
    step: number | false;
}

export interface GroupConstraintConfig {
    margin: number | null;
    limit: number | null;
    padding: [number, number] | null;
}

// A combined constraint for one assignment of group members to segments:
// legal deltas are `a + t * p` (integer t) within [lo, hi], or any real
// value within [lo, hi] when no member lands on a stepped segment.
interface DeltaVector {
    a: number;
    p: number;
    lo: number;
    hi: number;
    continuous: boolean;
}

function isNumeric(value: unknown): value is number {
    return typeof value === "number" && !isNaN(value) && isFinite(value);
}

export function isSafeIntegerValue(value: unknown): value is number {
    return isNumeric(value) && Math.floor(value) === value && Math.abs(value) <= 9007199254740991;
}

// a mod m, always in [0, m)
function imod(a: number, m: number): number {
    return ((a % m) + m) % m;
}

function igcd(a: number, b: number): number {
    a = Math.abs(a);
    b = Math.abs(b);
    while (b) {
        const t = a % b;
        a = b;
        b = t;
    }
    return a;
}

// floor(a / b) for safe integers, guarded against float division rounding.
function ifloorDiv(a: number, b: number): number {
    let q = Math.floor(a / b);
    while (q * b > a) {
        q--;
    }
    while ((q + 1) * b <= a) {
        q++;
    }
    return q;
}

function iceilDiv(a: number, b: number): number {
    return -ifloorDiv(-a, b);
}

// (a * b) mod m, exact for 0 <= a, b < m <= 2^52.
function mulmod(a: number, b: number, m: number): number {
    let result = 0;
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
function modInverse(a: number, m: number): number | null {
    if (m === 1) {
        return 0;
    }

    let oldR = imod(a, m);
    let r = m;
    let oldS = 1;
    let s = 0;

    while (r !== 0) {
        const q = ifloorDiv(oldR, r);
        const nextR = oldR - q * r;
        const nextS = imod(oldS - mulmod(q, s, m), m);
        oldR = r;
        r = nextR;
        oldS = s;
        s = nextS;
    }

    return oldR === 1 ? oldS : null;
}

// Combine d === A (mod P) with d === a (mod p). Returns [A', P'] with
// P' = lcm(P, p), or null when the congruences are inconsistent.
function combineCongruences(A: number, P: number, a: number, p: number): [number, number] | null {
    const g = igcd(P, p);

    if (imod(a - A, g) !== 0) {
        return null;
    }

    const m2 = p / g;

    if (m2 === 1) {
        return [A, P];
    }

    const inverse = modInverse(imod(P / g, m2), m2);

    if (inverse === null) {
        return null;
    }

    const t0 = mulmod(imod((a - A) / g, m2), inverse, m2);
    const combinedA = A + P * t0;
    const combinedP = P * m2;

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
export function parseValueGroups(entry: unknown, handleCount: number): number[][] {
    if (!Array.isArray(entry) || !entry.length) {
        throw new Error("noUiSlider: 'valueGroups' must be a non-empty array of handle index groups.");
    }

    const used: { [index: number]: boolean } = {};

    return entry.map(function (group) {
        if (!Array.isArray(group) || group.length < 2) {
            throw new Error("noUiSlider: every 'valueGroups' entry must list at least two handle indexes.");
        }

        const normalized = group.map(function (index) {
            if (!isSafeIntegerValue(index) || index < 0 || index >= handleCount) {
                throw new Error("noUiSlider: 'valueGroups' contains invalid handle index " + index + ".");
            }

            return index;
        });

        for (let i = 1; i < normalized.length; i++) {
            if (normalized[i] !== normalized[i - 1] + 1) {
                throw new Error(
                    "noUiSlider: 'valueGroups' entries must be ascending runs of consecutive handle indexes."
                );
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
export function validateGroupSegments(segments: GroupSegment[], explicitSteps: boolean[]): void {
    let lcm = 1;

    for (let i = 0; i < segments.length; i++) {
        const segment = segments[i];

        if (!isSafeIntegerValue(segment.start) || !isSafeIntegerValue(segment.end)) {
            throw new Error("noUiSlider: 'range' values must be safe integers when 'valueGroups' is used.");
        }

        const isMaxSegment = i === segments.length - 1;

        if (!isMaxSegment && !explicitSteps[i]) {
            throw new Error(
                "noUiSlider: every non-max segment needs an explicit positive integer step when 'valueGroups' is used."
            );
        }

        if (segment.step !== false) {
            if (!isSafeIntegerValue(segment.step) || segment.step <= 0) {
                throw new Error("noUiSlider: segment steps must be positive safe integers when 'valueGroups' is used.");
            }

            const divisor = igcd(lcm, segment.step);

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
export class ValueGroupConstraint {
    private segments: GroupSegment[];
    private latticeSegments: GroupSegment[];
    private groups: number[][];
    private handleGroup: (number | null)[];
    private handleCount: number;
    private margin: number | null;
    private limit: number | null;
    private padding: [number, number] | null;
    private minValue: number;
    private maxValue: number;

    public constructor(
        segments: GroupSegment[],
        groups: number[][],
        handleCount: number,
        config: GroupConstraintConfig
    ) {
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

        for (let handle = 0; handle < handleCount; handle++) {
            this.handleGroup.push(null);
        }

        this.groups.forEach((group, groupIndex) => {
            group.forEach((handle) => {
                this.handleGroup[handle] = groupIndex;
            });
        });
    }

    public getGroups(): number[][] {
        return this.groups.map(function (group) {
            return group.slice();
        });
    }

    public isGrouped(handleNumber: number): boolean {
        return this.handleGroup[handleNumber] !== null;
    }

    // The group (member handle indexes) a handle belongs to, or null.
    public groupOf(handleNumber: number): number[] | null {
        const groupIndex = this.handleGroup[handleNumber];
        return groupIndex === null ? null : this.groups[groupIndex].slice();
    }

    private segmentOf(value: number): GroupSegment {
        for (let i = 0; i < this.segments.length; i++) {
            if (value <= this.segments[i].end) {
                return this.segments[i];
            }
        }

        return this.segments[this.segments.length - 1];
    }

    // Whether a value is recognized as legal: in range and either a range
    // breakpoint, the range maximum, any value in an unstepped segment, or
    // an exact multiple of the step of its segment.
    public isLegalValue(value: number): boolean {
        if (!isNumeric(value) || value < this.minValue || value > this.maxValue) {
            return false;
        }

        for (let i = 0; i < this.segments.length; i++) {
            if (value === this.segments[i].start) {
                return true;
            }
        }

        if (value === this.maxValue) {
            return true;
        }

        const segment = this.segmentOf(value);

        if (segment.step === false) {
            return true;
        }

        return isSafeIntegerValue(value) && imod(value - segment.start, segment.step) === 0;
    }

    // Snap a (slightly float-noised) legal value back to its exact lattice
    // point. Values inside unstepped segments are returned unchanged.
    public canonicalize(value: number): number {
        if (!isNumeric(value)) {
            return value;
        }

        if (value <= this.minValue) {
            return this.minValue;
        }

        if (value >= this.maxValue) {
            return this.maxValue;
        }

        let best = this.minValue;
        let bestDistance = Infinity;

        for (let i = 0; i < this.segments.length; i++) {
            const segment = this.segments[i];

            if (segment.step === false) {
                if (value >= segment.start && value <= segment.end) {
                    return value;
                }

                continue;
            }

            let candidate =
                segment.start + Math.round((value - segment.start) / segment.step) * segment.step;
            candidate = Math.min(Math.max(candidate, segment.start), segment.end);

            const distance = Math.abs(candidate - value);

            if (distance < bestDistance) {
                bestDistance = distance;
                best = candidate;
            }
        }

        return best;
    }

    // Whether a complete value state is legal: every value legal, handles
    // ordered, margin/limit satisfied between handles that are not in the
    // same group, and padding satisfied at the edges.
    public validateState(values: number[]): boolean {
        if (values.length !== this.handleCount) {
            return false;
        }

        for (let handle = 0; handle < this.handleCount; handle++) {
            if (!this.isLegalValue(values[handle])) {
                return false;
            }
        }

        for (let handle = 0; handle < this.handleCount - 1; handle++) {
            const gap = values[handle + 1] - values[handle];

            if (gap < -GROUP_EPSILON) {
                return false;
            }

            const sameGroup =
                this.handleGroup[handle] !== null && this.handleGroup[handle] === this.handleGroup[handle + 1];

            if (!sameGroup) {
                if (this.margin !== null && gap < this.margin - GROUP_EPSILON) {
                    return false;
                }

                if (this.limit !== null && gap > this.limit + GROUP_EPSILON) {
                    return false;
                }
            }
        }

        if (this.padding !== null) {
            if (values[0] < this.minValue + this.padding[0] - GROUP_EPSILON) {
                return false;
            }

            if (values[this.handleCount - 1] > this.maxValue - this.padding[1] + GROUP_EPSILON) {
                return false;
            }
        }

        return true;
    }

    // The interval of deltas every group member may apply, from the range,
    // padding and margin/limit towards handles outside the group.
    private deltaInterval(values: number[], members: number[]): [number, number] {
        let lo = -Infinity;
        let hi = Infinity;

        for (let k = 0; k < members.length; k++) {
            const member = members[k];
            const value = values[member];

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

        const first = members[0];
        const last = members[members.length - 1];

        if (first > 0) {
            const neighbor = this.canonicalize(values[first - 1]);

            if (this.margin !== null) {
                lo = Math.max(lo, neighbor + this.margin - values[first]);
            }

            if (this.limit !== null) {
                hi = Math.min(hi, neighbor + this.limit - values[first]);
            }
        }

        if (last < this.handleCount - 1) {
            const neighbor = this.canonicalize(values[last + 1]);

            if (this.margin !== null) {
                hi = Math.min(hi, neighbor - this.margin - values[last]);
            }

            if (this.limit !== null) {
                lo = Math.max(lo, neighbor - this.limit - values[last]);
            }
        }

        return [lo, hi];
    }

    // Enumerate the legal delta sets for every monotone assignment of group
    // members to range segments. The number of assignments depends on the
    // segment and member counts only.
    private enumerateVectors(members: number[], values: number[], lo: number, hi: number): DeltaVector[] {
        const vectors: DeltaVector[] = [];
        const assignment: number[] = [];

        const recurse = (memberIndex: number, minSegment: number): void => {
            if (memberIndex === members.length) {
                this.buildVector(members, values, assignment, lo, hi, vectors);
                return;
            }

            for (let segment = minSegment; segment < this.latticeSegments.length; segment++) {
                assignment[memberIndex] = segment;
                recurse(memberIndex + 1, segment);
            }
        };

        recurse(0, 0);

        return vectors;
    }

    private buildVector(
        members: number[],
        values: number[],
        assignment: number[],
        lo: number,
        hi: number,
        out: DeltaVector[]
    ): void {
        let vectorLo = lo;
        let vectorHi = hi;
        let a = 0;
        let p = 1;
        let stepped = false;

        for (let k = 0; k < members.length; k++) {
            const segment = this.latticeSegments[assignment[k]];
            const value = values[members[k]];

            vectorLo = Math.max(vectorLo, segment.start - value);
            vectorHi = Math.min(vectorHi, segment.end - value);

            if (vectorLo > vectorHi) {
                return;
            }

            if (segment.step !== false) {
                stepped = true;

                const combined = combineCongruences(a, p, imod(segment.start - value, segment.step), segment.step);

                if (combined === null) {
                    return;
                }

                a = combined[0];
                p = combined[1];
            }
        }

        out.push({ a: a, p: p, lo: vectorLo, hi: vectorHi, continuous: !stepped });
    }

    /**
     * The common legal delta closest to `requestedDelta` without exceeding
     * it in the requested direction, or null when there is none. Used for
     * drag, tap and setHandle.
     */
    public solveDelta(values: number[], handleNumber: number, requestedDelta: number): number | null {
        const group = this.groupOf(handleNumber);

        if (group === null || !isNumeric(requestedDelta) || requestedDelta === 0) {
            return null;
        }

        const direction = requestedDelta > 0 ? 1 : -1;
        const amount = Math.abs(requestedDelta);
        const interval = this.deltaInterval(values, group);

        if (interval[0] > interval[1]) {
            return null;
        }

        const vectors = this.enumerateVectors(group, values, interval[0], interval[1]);
        let best: number | null = null;

        for (let i = 0; i < vectors.length; i++) {
            const vector = vectors[i];
            let candidate: number | null = null;

            if (vector.continuous) {
                if (direction > 0) {
                    candidate = Math.min(vector.hi, amount);

                    if (candidate < vector.lo || candidate <= 0) {
                        candidate = null;
                    }
                } else {
                    candidate = Math.max(vector.lo, -amount);

                    if (candidate > vector.hi || candidate >= 0) {
                        candidate = null;
                    }
                }
            } else if (direction > 0) {
                candidate = vector.a + ifloorDiv(Math.min(vector.hi, amount) - vector.a, vector.p) * vector.p;

                if (candidate < Math.max(vector.lo, 1)) {
                    candidate = null;
                }
            } else {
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
    }

    /**
     * The `count`-th common legal position away from zero in a direction
     * (1 = up, -1 = down), or null when there are fewer. Used for keyboard
     * movement, where `count` is 1 for arrow keys and the page multiplier
     * for PageUp/PageDown.
     */
    public stepDelta(values: number[], handleNumber: number, direction: number, count: number): number | null {
        const group = this.groupOf(handleNumber);
        const steps = Math.floor(count);

        if (group === null || steps < 1) {
            return null;
        }

        const interval = this.deltaInterval(values, group);

        if (interval[0] > interval[1]) {
            return null;
        }

        const vectors = this.enumerateVectors(group, values, interval[0], interval[1]);

        interface Cursor {
            value: number;
            step: number;
            end: number;
        }

        // One cursor per vector, walking legal deltas away from zero. In
        // unstepped segments the keyboard moves by one value unit.
        let cursors: Cursor[] = [];

        for (let i = 0; i < vectors.length; i++) {
            const vector = vectors[i];
            const p = vector.continuous ? 1 : vector.p;
            const a = vector.continuous ? 0 : vector.a;

            if (direction > 0) {
                const first = a + iceilDiv(Math.max(vector.lo, 1) - a, p) * p;

                if (first <= vector.hi) {
                    cursors.push({ value: first, step: p, end: vector.hi });
                }
            } else {
                const first = a + ifloorDiv(Math.min(vector.hi, -1) - a, p) * p;

                if (first >= vector.lo) {
                    cursors.push({ value: first, step: -p, end: vector.lo });
                }
            }
        }

        let emitted = 0;
        let last: number | null = null;

        while (emitted < steps) {
            let bestIndex = -1;

            for (let i = 0; i < cursors.length; i++) {
                if (
                    bestIndex === -1 ||
                    (direction > 0
                        ? cursors[i].value < cursors[bestIndex].value
                        : cursors[i].value > cursors[bestIndex].value)
                ) {
                    bestIndex = i;
                }
            }

            if (bestIndex === -1) {
                return null;
            }

            const value = cursors[bestIndex].value;
            const remaining: Cursor[] = [];

            for (let i = 0; i < cursors.length; i++) {
                const cursor = cursors[i];

                if (cursor.value === value) {
                    const next = cursor.value + cursor.step;

                    if (direction > 0 ? next <= cursor.end : next >= cursor.end) {
                        remaining.push({ value: next, step: cursor.step, end: cursor.end });
                    }
                } else {
                    remaining.push(cursor);
                }
            }

            cursors = remaining;
            emitted++;
            last = value;
        }

        return last;
    }

    /**
     * The farthest common legal delta in a direction (1 = up, -1 = down),
     * or null when the group cannot move. Used for Home/End keys.
     */
    public extremeDelta(values: number[], handleNumber: number, direction: number): number | null {
        const group = this.groupOf(handleNumber);

        if (group === null) {
            return null;
        }

        const interval = this.deltaInterval(values, group);

        if (interval[0] > interval[1]) {
            return null;
        }

        const vectors = this.enumerateVectors(group, values, interval[0], interval[1]);
        let best: number | null = null;

        for (let i = 0; i < vectors.length; i++) {
            const vector = vectors[i];
            let candidate: number;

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
            } else {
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
    }
}
