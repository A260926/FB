/**
 * Pixel-level size constraints reported by component containers and
 * composed through the nested row/column/stack item tree.
 *
 * All values are CSS pixels. A maximum of Number.POSITIVE_INFINITY
 * means "unbounded".
 *
 * @public
 */

/**
 * A complete, validated set of pixel constraints for one box along both axes.
 * @public
 */
export interface SizeConstraints {
    readonly minWidth: number;
    readonly maxWidth: number;
    readonly minHeight: number;
    readonly maxHeight: number;
}

/**
 * Partial constraint report submitted by a component through
 * `ComponentContainer.reportSizeConstraints`.
 *
 * Omitted minimums default to `0`; omitted maximums default to
 * Number.POSITIVE_INFINITY (unbounded).
 *
 * @public
 */
export interface SizeConstraintsReport {
    minWidth?: number;
    maxWidth?: number;
    minHeight?: number;
    maxHeight?: number;
}

/**
 * Thrown when a {@link SizeConstraintsReport} cannot be accepted.
 * The whole report is rejected atomically: no field of the previous
 * constraints is changed.
 * @public
 */
export class ConstraintReportError extends Error {
    /** @internal */
    constructor(
        public readonly field: keyof SizeConstraintsReport | 'axisRange',
        message: string,
    ) {
        super(`Invalid size constraints report for "${field}": ${message}`);
        this.name = 'ConstraintReportError';
    }
}

/** @public */
export const UNBOUNDED_SIZE = Number.POSITIVE_INFINITY;

/**
 * The constraints a container reports before any explicit report:
 * every minimum is `0` and every maximum is unbounded.
 * @public
 */
export const DEFAULT_SIZE_CONSTRAINTS: SizeConstraints = Object.freeze({
    minWidth: 0,
    maxWidth: Number.POSITIVE_INFINITY,
    minHeight: 0,
    maxHeight: Number.POSITIVE_INFINITY,
});

/** @internal */
export type ConstraintAxis = 'width' | 'height';

/** @internal */
export interface AxisConstraints {
    min: number;
    max: number;
}

/** @internal */
export function clampNumber(value: number, min: number, max: number): number {
    if (value < min) {
        return min;
    }
    if (value > max) {
        return max;
    }
    return value;
}

/** @internal */
export function addPixelValues(...values: readonly number[]): number {
    let total = 0;
    for (const value of values) {
        total += value;
    }
    return total;
}

function resolveMinimum(value: number | undefined, field: keyof SizeConstraintsReport): number {
    if (value === undefined) {
        return 0;
    }
    if (typeof value !== 'number' || !Number.isFinite(value) || value < 0) {
        throw new ConstraintReportError(field, `minimum must be a finite non-negative number of pixels, got ${String(value)}`);
    }
    return value;
}

function resolveMaximum(value: number | undefined, field: keyof SizeConstraintsReport): number {
    if (value === undefined) {
        return Number.POSITIVE_INFINITY;
    }
    if (typeof value !== 'number' || Number.isNaN(value) || value < 0 || value === Number.NEGATIVE_INFINITY) {
        throw new ConstraintReportError(field, `maximum must be a non-negative number of pixels or Infinity, got ${String(value)}`);
    }
    return value;
}

/**
 * Validates and normalizes a constraints report.
 *
 * The report is validated as a whole before any result is returned, so a
 * caller can only observe a complete, legal {@link SizeConstraints} object.
 *
 * @throws {@link ConstraintReportError} if any field is illegal or a
 *         minimum exceeds its corresponding maximum.
 * @public
 */
export function normalizeSizeConstraintsReport(report: SizeConstraintsReport | null | undefined): SizeConstraints {
    const source: SizeConstraintsReport = report ?? {};

    const minWidth = resolveMinimum(source.minWidth, 'minWidth');
    const maxWidth = resolveMaximum(source.maxWidth, 'maxWidth');
    const minHeight = resolveMinimum(source.minHeight, 'minHeight');
    const maxHeight = resolveMaximum(source.maxHeight, 'maxHeight');

    if (maxWidth < minWidth) {
        throw new ConstraintReportError(
            'axisRange',
            `maxWidth (${maxWidth}) is smaller than minWidth (${minWidth})`,
        );
    }
    if (maxHeight < minHeight) {
        throw new ConstraintReportError(
            'axisRange',
            `maxHeight (${maxHeight}) is smaller than minHeight (${minHeight})`,
        );
    }

    return { minWidth, maxWidth, minHeight, maxHeight };
}

/** @internal */
export function getAxisConstraints(constraints: SizeConstraints, axis: ConstraintAxis): AxisConstraints {
    return axis === 'width'
        ? { min: constraints.minWidth, max: constraints.maxWidth }
        : { min: constraints.minHeight, max: constraints.maxHeight };
}

/** @internal */
export function withAddedAxis(constraints: SizeConstraints, axis: ConstraintAxis, thickness: number): SizeConstraints {
    const extra = Math.max(0, thickness);
    if (axis === 'width') {
        return {
            minWidth: constraints.minWidth + extra,
            maxWidth: addPixelValues(constraints.maxWidth, extra),
            minHeight: constraints.minHeight,
            maxHeight: constraints.maxHeight,
        };
    }
    return {
        minWidth: constraints.minWidth,
        maxWidth: constraints.maxWidth,
        minHeight: constraints.minHeight + extra,
        maxHeight: addPixelValues(constraints.maxHeight, extra),
    };
}

/**
 * Combines the constraints of the children of a linear row/column container
 * into the constraints of the container's own outer box.
 *
 * - Along the container's main axis the children are laid out one after
 *   another, so their main-axis intervals are **summed** and the actual
 *   splitter thicknesses (`splitterCount * splitterThickness`) are added.
 * - Along the cross axis every child is stretched to the same size, so the
 *   feasible cross interval is the **intersection** of the children's
 *   cross intervals (`max of minimums`, `min of maximums`).
 *
 * @internal
 */
export function composeLinearConstraints(parameters: {
    mainAxis: ConstraintAxis;
    children: readonly SizeConstraints[];
    splitterThickness: number;
    splitterCount: number;
}): SizeConstraints {
    const { mainAxis, children, splitterThickness, splitterCount } = parameters;
    const splitterOccupancy = Math.max(0, splitterCount) * Math.max(0, splitterThickness);

    const mainMinKey = mainAxis === 'width' ? 'minWidth' : 'minHeight';
    const mainMaxKey = mainAxis === 'width' ? 'maxWidth' : 'maxHeight';
    const crossMinKey = mainAxis === 'width' ? 'minHeight' : 'minWidth';
    const crossMaxKey = mainAxis === 'width' ? 'maxHeight' : 'maxWidth';

    let mainMin = splitterOccupancy;
    let mainMax = splitterOccupancy;
    let crossMin = 0;
    let crossMax = Number.POSITIVE_INFINITY;

    for (const child of children) {
        mainMin += child[mainMinKey];
        mainMax = addPixelValues(mainMax, child[mainMaxKey]);
        crossMin = Math.max(crossMin, child[crossMinKey]);
        crossMax = Math.min(crossMax, child[crossMaxKey]);
    }

    if (mainAxis === 'width') {
        return { minWidth: mainMin, maxWidth: mainMax, minHeight: crossMin, maxHeight: crossMax };
    }
    return { minWidth: crossMin, maxWidth: crossMax, minHeight: mainMin, maxHeight: mainMax };
}

/**
 * Feasible interval for the **before** side of a splitter when the two
 * adjacent sides share a fixed total main-axis size `total`
 * (`beforeSize + afterSize == total`).
 *
 * Given the before side size `B`, the after side size is `total - B`.
 * Intersecting both sides' intervals yields:
 *
 * ```
 * B >= before.min
 * B <= before.max
 * B >= total - after.max
 * B <= total - after.min
 * ```
 *
 * The returned interval is always clipped to `[0, total]` so callers can
 * never produce negative sizes. `feasible` is false when the two minimums
 * cannot both be satisfied inside `total` (the overflow condition); in that
 * case {@link clampSplitBoundary} degrades to clamping into `[0, total]`.
 *
 * @internal
 */
export function adjacentSplitInterval(
    before: AxisConstraints,
    after: AxisConstraints,
    total: number,
): { minBefore: number; maxBefore: number; feasible: boolean } {
    const safeTotal = Math.max(0, total);
    const lower = Math.max(0, before.min, safeTotal - after.max);
    const upper = Math.min(safeTotal, before.max, safeTotal - after.min);
    const feasible = lower <= upper + 1e-9;
    return {
        minBefore: Math.min(lower, upper),
        maxBefore: Math.max(lower, upper),
        feasible,
    };
}

/**
 * Clamps a desired before-side boundary into the interval returned by
 * {@link adjacentSplitInterval}. When the interval is infeasible (overflow),
 * the candidate is only clamped to the non-negative `[0, total]` range.
 * @internal
 */
export function clampSplitBoundary(
    desiredBefore: number,
    interval: { minBefore: number; maxBefore: number; feasible: boolean },
    total: number,
): number {
    const safeTotal = Math.max(0, total);
    if (interval.feasible) {
        return clampNumber(desiredBefore, interval.minBefore, interval.maxBefore);
    }
    return clampNumber(desiredBefore, 0, safeTotal);
}

/**
 * Distributes a fixed pixel total among children while respecting each
 * child's `[min, max]` constraints and keeping the configured relative
 * weights (the saved percentages) as the proportional target.
 *
 * The result is an array of integer pixel sizes whose sum equals `total`
 * whenever the constraints admit it (`sum(min) <= total <= sum(max)`).
 * In the defensive overflow case (`total < sum(min)`) every child receives
 * at least its rounded-up minimum; the caller is expected to enlarge the
 * viewport instead of relying on this path.
 *
 * @internal
 */
export function allocateConstrainedSizes(
    weights: readonly number[],
    minimums: readonly number[],
    maximums: readonly number[],
    total: number,
): number[] {
    const count = weights.length;
    if (count === 0) {
        return [];
    }

    const targetTotal = Math.max(0, Math.round(total));
    const min = minimums.map((value) => Math.max(0, Math.ceil(Number.isFinite(value) ? value : 0)));
    const max = maximums.map((value, index) =>
        Number.isFinite(value) ? Math.max(min[index], Math.floor(value)) : Number.POSITIVE_INFINITY,
    );

    const minSum = min.reduce((sum, value) => sum + value, 0);
    if (targetTotal <= minSum) {
        // Overflow: guarantee every minimum. The top-level overflow layout
        // enlarges the tree so this branch normally does not drive rendering.
        return min.slice();
    }

    const positiveWeights = weights.map((value) => (Number.isFinite(value) && value > 0 ? value : 0));
    const weightSum = positiveWeights.reduce((sum, value) => sum + value, 0) || count;

    // Continuous constrained proportional allocation with iterative
    // clamp-and-redistribute of the residual among unbound children.
    const sizes = positiveWeights.map((weight) => (targetTotal * weight) / weightSum);

    for (let iteration = 0; iteration < 256; iteration++) {
        for (let i = 0; i < count; i++) {
            sizes[i] = clampNumber(sizes[i], min[i], max[i]);
        }

        const currentSum = sizes.reduce((sum, value) => sum + value, 0);
        const residual = targetTotal - currentSum;
        if (Math.abs(residual) < 1e-7) {
            break;
        }

        const direction = residual > 0 ? 1 : -1;
        const freeIndexes: number[] = [];
        for (let i = 0; i < count; i++) {
            if (direction > 0 ? sizes[i] < max[i] - 1e-9 : sizes[i] > min[i] + 1e-9) {
                freeIndexes.push(i);
            }
        }
        if (freeIndexes.length === 0) {
            break;
        }

        const freeWeightSum = freeIndexes.reduce(
            (sum, index) => sum + (positiveWeights[index] > 0 ? positiveWeights[index] : 1),
            0,
        );
        for (const index of freeIndexes) {
            const weight = positiveWeights[index] > 0 ? positiveWeights[index] : 1;
            sizes[index] += residual * (weight / freeWeightSum);
        }
    }

    for (let i = 0; i < count; i++) {
        sizes[i] = clampNumber(sizes[i], min[i], max[i]);
    }

    // Integerize with largest remainders, never violating a minimum.
    const integerSizes = sizes.map((value) => Math.floor(value));
    let remainder = targetTotal - integerSizes.reduce((sum, value) => sum + value, 0);

    const fractionalOrder = Array.from({ length: count }, (_, index) => index)
        .sort((a, b) => (sizes[b] - Math.floor(sizes[b])) - (sizes[a] - Math.floor(sizes[a])));

    let guard = 0;
    while (remainder > 0 && guard < count * 2 + 4) {
        let addedInPass = false;
        for (const index of fractionalOrder) {
            if (remainder <= 0) {
                break;
            }
            if (max[index] === Number.POSITIVE_INFINITY || integerSizes[index] < max[index]) {
                integerSizes[index] += 1;
                remainder -= 1;
                addedInPass = true;
            }
        }
        if (!addedInPass) {
            break; // Every child is at its finite maximum; sum cannot reach total.
        }
        guard++;
    }

    return integerSizes;
}
