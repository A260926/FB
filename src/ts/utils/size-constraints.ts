import { ApiError } from '../errors/external-error';

/**
 * Pixel-level size constraints reported by a component container.
 *
 * All values are CSS pixels measured against the box Golden Layout allocates
 * to the component (the `.lm_content` container). `Number.POSITIVE_INFINITY`
 * means "no upper bound".
 *
 * @public
 */
export interface SizeConstraints {
    readonly minWidth: number;
    readonly maxWidth: number;
    readonly minHeight: number;
    readonly maxHeight: number;
}

/**
 * A partial constraints report. Every field is optional; omitted minimums
 * default to `0` and omitted maximums default to {@link UNLIMITED_SIZE}.
 *
 * The report is validated atomically: if any axis describes an illegal
 * interval (negative minimum, non-numeric value, `min > max`, ...) the whole
 * report is rejected and the previously accepted constraints stay in force.
 *
 * @public
 */
export type SizeConstraintsReport = {
    minWidth?: number;
    maxWidth?: number;
    minHeight?: number;
    maxHeight?: number;
};

/** Sentinel used for maximum sizes that are unbounded.
 * @public
 */
export const UNLIMITED_SIZE: number = Number.POSITIVE_INFINITY;

/**
 * The constraints every component starts with: everything from zero up to
 * infinity on both axes.
 * @public
 */
export function createDefaultSizeConstraints(): SizeConstraints {
    return Object.freeze({
        minWidth: 0,
        maxWidth: UNLIMITED_SIZE,
        minHeight: 0,
        maxHeight: UNLIMITED_SIZE,
    });
}

/**
 * A feasible pixel interval for one axis of a layout item's outer box.
 * `max` may be {@link UNLIMITED_SIZE}.
 * @internal
 */
export interface AxisInterval {
    min: number;
    max: number;
}

const REPORT_KEYS = ['minWidth', 'maxWidth', 'minHeight', 'maxHeight'] as const;
type ReportKey = typeof REPORT_KEYS[number];

function invalidReport(message: string): never {
    throw new ApiError(`Invalid size constraints report: ${message}. The entire report was rejected and the previous constraints were kept.`);
}

function readFiniteNonNegative(value: unknown, key: ReportKey): number {
    if (typeof value !== 'number' || Number.isNaN(value) || !Number.isFinite(value)) {
        invalidReport(`'${key}' must be a finite number of pixels (use Number.POSITIVE_INFINITY only for a maximum)`);
    }
    if (value < 0) {
        invalidReport(`'${key}' must not be negative (received ${value})`);
    }
    return value;
}

function readMaximum(value: unknown, key: ReportKey): number {
    if (value === undefined) {
        return UNLIMITED_SIZE;
    }
    if (typeof value !== 'number' || Number.isNaN(value) || value === Number.NEGATIVE_INFINITY) {
        invalidReport(`'${key}' must be a non-negative finite number or Number.POSITIVE_INFINITY`);
    }
    if (value < 0) {
        invalidReport(`'${key}' must not be negative (received ${value})`);
    }
    return value;
}

/**
 * Validates and normalises a constraints report. Missing fields take the
 * default (`0` minimum, infinity maximum). Throws {@link ApiError} when the
 * report as a whole is illegal; callers must not apply any part of it.
 *
 * @public
 */
export function normalizeSizeConstraintsReport(report: SizeConstraintsReport | null | undefined | unknown): SizeConstraints {
    if (report === null || typeof report !== 'object' || Array.isArray(report)) {
        invalidReport('report must be an object containing minWidth/maxWidth/minHeight/maxHeight');
    }

    const source = report as Record<string, unknown>;

    const minWidth = source.minWidth === undefined ? 0 : readFiniteNonNegative(source.minWidth, 'minWidth');
    const minHeight = source.minHeight === undefined ? 0 : readFiniteNonNegative(source.minHeight, 'minHeight');
    const maxWidth = readMaximum(source.maxWidth, 'maxWidth');
    const maxHeight = readMaximum(source.maxHeight, 'maxHeight');

    if (minWidth > maxWidth) {
        invalidReport(`minWidth (${minWidth}) must be <= maxWidth (${maxWidth})`);
    }
    if (minHeight > maxHeight) {
        invalidReport(`minHeight (${minHeight}) must be <= maxHeight (${maxHeight})`);
    }

    return Object.freeze({ minWidth, maxWidth, minHeight, maxHeight });
}

/** Clamps `value` into `[min, max]`; `NaN` resolves to `min`.
 * @internal
 */
export function clampToInterval(value: number, min: number, max: number): number {
    if (Number.isNaN(value)) {
        return min;
    }
    if (value < min) {
        return min;
    }
    if (value > max) {
        return max;
    }
    return value;
}

function addSizes(a: number, b: number): number {
    if (a === UNLIMITED_SIZE || b === UNLIMITED_SIZE) {
        return UNLIMITED_SIZE;
    }
    return a + b;
}

/**
 * Combines intervals of children laid out along the same axis (row children
 * for width, column children for height): the parent must be at least the
 * sum of the child minimums plus the separator occupancy `gap`.
 * @internal
 */
export function sumIntervals(intervals: readonly AxisInterval[], gap = 0): AxisInterval {
    let min = gap;
    let max = gap;
    for (const interval of intervals) {
        min += interval.min;
        max = addSizes(max, interval.max);
    }
    return { min, max };
}

/**
 * Combines intervals of children stretched across the cross axis of a
 * row/column: every child receives the same cross size, so the feasible range
 * is the intersection of all child intervals. An empty intersection
 * (`min > max`) means the cross-axis requirements conflict.
 * @internal
 */
export function intersectIntervals(intervals: readonly AxisInterval[]): AxisInterval {
    let min = 0;
    let max = UNLIMITED_SIZE;
    for (const interval of intervals) {
        min = Math.max(min, interval.min);
        max = Math.min(max, interval.max);
    }
    return { min, max };
}

/** @internal */
export function isIntervalFeasible(interval: AxisInterval): boolean {
    return interval.min <= interval.max;
}

/**
 * Result of allocating one row/column track.
 * @internal
 */
export interface AxisAllocation {
    /** Integer pixel size assigned to each child outer box, in child order. */
    readonly sizes: number[];
    /**
     * True when every child interval could be satisfied inside `track`.
     * False means the total minimums exceed the track (overflow layout);
     * `sizes` then holds the minimums that must be preserved.
     */
    readonly feasible: boolean;
    /** Pixels by which the total minimums exceed the available track (0 when feasible). */
    readonly overflowPixels: number;
    /** Total of the requested minimums (including any integer rounding). */
    readonly totalMinimum: number;
}

/**
 * Allocates `track` pixels between `count` children whose main-axis intervals
 * are `intervals`, preserving the preferred relative weights `preferredRatios`
 * (Golden Layout percentages that normally sum to 100).
 *
 * The algorithm:
 *  - integer bounds are derived from the reported pixel intervals (minimums
 *    round up, maximums round down so applied integer sizes always satisfy
 *    the report);
 *  - if the sum of minimums exceeds the track, the allocation is reported as
 *    overflow and every child gets its minimum (the caller enables scrolling);
 *  - otherwise a bounded proportional water-fill follows the preferred ratios,
 *    and a largest-remainder rounding produces integer sizes that sum exactly
 *    to the track whenever the total maximums permit it.
 *
 * @internal
 */
export function allocateAxisSizes(
    track: number,
    intervals: readonly AxisInterval[],
    preferredRatios: readonly number[],
): AxisAllocation {
    const count = intervals.length;
    if (count === 0) {
        return { sizes: [], feasible: true, overflowPixels: 0, totalMinimum: 0 };
    }

    const lowerBounds = new Array<number>(count);
    const upperBounds = new Array<number>(count);
    let totalMinimum = 0;
    let totalMaximum = 0;
    for (let i = 0; i < count; i++) {
        const interval = intervals[i];
        const lo = Math.max(0, Math.ceil(interval.min));
        const hi = interval.max === UNLIMITED_SIZE ? UNLIMITED_SIZE : Math.max(lo, Math.floor(interval.max));
        lowerBounds[i] = lo;
        upperBounds[i] = hi;
        totalMinimum += lo;
        totalMaximum = addSizes(totalMaximum, hi);
    }

    const availableTrack = Math.max(0, Math.round(track));

    if (totalMinimum > availableTrack) {
        // Overflow: preserve every minimum; the row/column becomes scrollable.
        return {
            sizes: lowerBounds.slice(),
            feasible: false,
            overflowPixels: totalMinimum - availableTrack,
            totalMinimum,
        };
    }

    // All maximums together are smaller than the track: cap at maximums and
    // leave the unused slack at the end of the track.
    if (totalMaximum < availableTrack) {
        return {
            sizes: upperBounds.slice(),
            feasible: true,
            overflowPixels: 0,
            totalMinimum,
        };
    }

    // Preferred weights (percentages). Fall back to equal shares when absent.
    const weights = new Array<number>(count);
    let weightTotal = 0;
    for (let i = 0; i < count; i++) {
        const ratio = preferredRatios[i];
        const weight = typeof ratio === 'number' && Number.isFinite(ratio) && ratio > 0 ? ratio : 0;
        weights[i] = weight;
        weightTotal += weight;
    }
    if (weightTotal <= 0) {
        for (let i = 0; i < count; i++) {
            weights[i] = 1;
        }
        weightTotal = count;
    }

    // Ideal continuous shares from the preferred ratios (these are the targets
    // the layout wants; bounds are only enforced by clamping + redistribution).
    const continuous = weights.map((weight) => (availableTrack * weight) / weightTotal);
    const fixed = new Array<boolean>(count).fill(false);

    // First pass: clamp ideal targets into their intervals and mark the clamped
    // items as fixed.
    for (let i = 0; i < count; i++) {
        if (continuous[i] < lowerBounds[i]) {
            continuous[i] = lowerBounds[i];
            fixed[i] = true;
        } else if (continuous[i] > upperBounds[i]) {
            continuous[i] = upperBounds[i];
            fixed[i] = true;
        }
    }

    // Iteratively redistribute the residual among the still-free items in
    // proportion to their preferred weights, clamping any item that reaches a
    // bound and fixing it for the next pass. Converges in at most `count` passes.
    let guard = 0;
    while (guard++ < count + 2) {
        const freeIndices: number[] = [];
        let freeWeight = 0;
        let currentSum = 0;
        for (let i = 0; i < count; i++) {
            currentSum += continuous[i];
            if (!fixed[i]) {
                freeIndices.push(i);
                freeWeight += weights[i];
            }
        }

        const residual = availableTrack - currentSum;
        if (Math.abs(residual) < 1e-9 || freeIndices.length === 0) {
            break;
        }
        if (freeWeight <= 0) {
            freeWeight = freeIndices.length;
            for (const i of freeIndices) {
                weights[i] = 1;
            }
        }

        let anyClamped = false;
        for (const i of freeIndices) {
            const share = residual * (weights[i] / freeWeight);
            const candidate = continuous[i] + share;
            if (candidate < lowerBounds[i]) {
                continuous[i] = lowerBounds[i];
                fixed[i] = true;
                anyClamped = true;
            } else if (candidate > upperBounds[i]) {
                continuous[i] = upperBounds[i];
                fixed[i] = true;
                anyClamped = true;
            } else {
                continuous[i] = candidate;
            }
        }
        if (!anyClamped) {
            break; // all free shares accepted; the total now equals the track
        }
    }

    // Floating-point safety net: dump any residual onto the first item with room.
    let residual = availableTrack - continuous.reduce((sum, value) => sum + value, 0);
    for (let i = 0; i < count && Math.abs(residual) > 1e-9; i++) {
        const room = upperBounds[i] - continuous[i];
        if (residual > 0 && room > 0) {
            const add = Math.min(residual, room);
            continuous[i] += add;
            residual -= add;
        } else if (residual < 0 && continuous[i] > lowerBounds[i]) {
            const reduce = Math.min(-residual, continuous[i] - lowerBounds[i]);
            continuous[i] -= reduce;
            residual += reduce;
        }
    }

    // Integer rounding with largest remainders, honouring integer bounds.
    const sizes = continuous.map((value) => Math.floor(value));
    let remainder = availableTrack - sizes.reduce((sum, value) => sum + value, 0);
    const fractionalOrder = continuous
        .map((value, i) => ({ i, fraction: value - Math.floor(value) }))
        .sort((a, b) => b.fraction - a.fraction)
        .map((entry) => entry.i);

    for (let k = 0; k < fractionalOrder.length && remainder > 0; k++) {
        const i = fractionalOrder[k];
        if (sizes[i] < upperBounds[i]) {
            sizes[i]++;
            remainder--;
        }
    }
    // Any remaining remainder (capacity edge cases) goes to items with room.
    for (let i = 0; i < count && remainder > 0; i++) {
        if (sizes[i] < upperBounds[i]) {
            sizes[i]++;
            remainder--;
        }
    }
    // Never emit negative sizes.
    for (let i = 0; i < count; i++) {
        if (sizes[i] < 0) {
            sizes[i] = 0;
        }
    }

    return { sizes, feasible: true, overflowPixels: 0, totalMinimum };
}

/**
 * Computes the feasible range of a splitter gesture offset (in pixels along
 * the row/column main axis) for the two items adjacent to a splitter.
 *
 * The offset is measured from the splitter's rest position: moving the splitter
 * by `offset` changes the before item's main size from `beforeSize` to
 * `beforeSize + offset` and the after item's from `afterSize` to
 * `afterSize - offset`. The returned interval is derived from the CURRENT
 * pixel sizes and the CURRENT aggregated constraints, so callers can recompute
 * it at any time (tab switch, new report, resize) and clamp the live gesture
 * position without snapping back to the drag-start ratio.
 *
 * @internal
 */
export function computeSplitterOffsetRange(
    beforeSize: number,
    afterSize: number,
    beforeInterval: AxisInterval,
    afterInterval: AxisInterval,
): AxisInterval {
    // beforeSize + offset ∈ [before.min, before.max]
    const minFromBefore = beforeInterval.min - beforeSize;
    const maxFromBefore = beforeInterval.max === UNLIMITED_SIZE ? UNLIMITED_SIZE : beforeInterval.max - beforeSize;
    // afterSize - offset ∈ [after.min, after.max]  =>  offset ∈ [afterSize - after.max, afterSize - after.min]
    const minFromAfter = afterInterval.max === UNLIMITED_SIZE ? Number.NEGATIVE_INFINITY : afterSize - afterInterval.max;
    const maxFromAfter = afterSize - afterInterval.min;

    return {
        min: Math.max(minFromBefore, minFromAfter),
        max: Math.min(maxFromBefore, maxFromAfter),
    };
}
