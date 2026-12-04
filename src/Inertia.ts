import { InertiaOptions } from "./types";

/**
 * The rolling window (ms) before release from which velocity samples are taken.
 */
export const INERTIA_VELOCITY_WINDOW = 80;

/**
 * A recorded effective touch-move sample in the drag's dist coordinate system.
 */
export interface InertiaSample {
    t: number;
    x: number;
    y: number;
}

/**
 * Signed initial velocity per axis in px/ms.
 */
export interface InertiaVelocity {
    velocityX: number;
    velocityY: number;
}

export type InertiaSessionStatus = "running" | "ended";

/**
 * Validate and normalize the `inertia` option.
 * Returns `null` when inertia must stay disabled (missing/malformed config).
 */
export function normalizeInertiaOptions(value: unknown): InertiaOptions | null {
    if (!value || typeof value !== "object") {
        return null;
    }
    const options = value as Partial<InertiaOptions>;
    const deceleration = Number(options.deceleration);

    if (!Number.isFinite(deceleration) || deceleration <= 0) {
        return null;
    }
    const boundsValue = options.bounds as Partial<InertiaOptions["bounds"]> | undefined;

    if (!boundsValue || typeof boundsValue !== "object") {
        return null;
    }
    const bounds = {
        left: Number(boundsValue.left),
        right: Number(boundsValue.right),
        top: Number(boundsValue.top),
        bottom: Number(boundsValue.bottom),
    };

    if (
        !Number.isFinite(bounds.left)
        || !Number.isFinite(bounds.right)
        || !Number.isFinite(bounds.top)
        || !Number.isFinite(bounds.bottom)
        || bounds.left > bounds.right
        || bounds.top > bounds.bottom
    ) {
        return null;
    }

    return { bounds, deceleration };
}

/**
 * Compute the release velocity from the effective touch-move samples inside
 * the last {@link INERTIA_VELOCITY_WINDOW} ms before `endTime`.
 *
 * The velocity is the coordinate difference between the oldest and the newest
 * sample in the window divided by their time difference. Returns `null` when
 * there are not two samples at distinct times or the newest sample is stale
 * (more than the window away from release).
 */
export function getInertiaVelocity(
    samples: InertiaSample[],
    endTime: number,
): InertiaVelocity | null {
    if (!samples || samples.length < 2 || !Number.isFinite(endTime)) {
        return null;
    }
    const newestSample = samples[samples.length - 1];

    if (!newestSample || !Number.isFinite(newestSample.t)) {
        return null;
    }
    // The last move must be fresh enough; a long hold before release is not a flick.
    if (endTime - newestSample.t > INERTIA_VELOCITY_WINDOW) {
        return null;
    }

    const windowStart = endTime - INERTIA_VELOCITY_WINDOW;
    let oldest: InertiaSample | null = null;
    let latest: InertiaSample | null = null;

    for (let i = 0; i < samples.length; ++i) {
        const sample = samples[i];

        if (sample.t < windowStart || !Number.isFinite(sample.t)) {
            continue;
        }
        if (!oldest || sample.t < oldest.t) {
            oldest = sample;
        }
        if (!latest || sample.t > latest.t) {
            latest = sample;
        }
    }

    if (!oldest || !latest || latest.t <= oldest.t) {
        return null;
    }

    const timeDiff = latest.t - oldest.t;

    return {
        velocityX: (latest.x - oldest.x) / timeDiff,
        velocityY: (latest.y - oldest.y) / timeDiff,
    };
}

/**
 * Per-axis constant-deceleration motion clamped to one bound interval.
 * Each axis stops independently either when its velocity reaches zero or when
 * it first reaches the corresponding boundary.
 */
export interface InertiaAxis {
    /** Position at session start (the release position). */
    start: number;
    /** Signed initial velocity in px/ms. */
    velocity: number;
    /** Positive deceleration magnitude in px/ms^2. */
    deceleration: number;
    min: number;
    max: number;
    /** Elapsed time (ms) at which the axis reaches its terminal position. */
    tEnd: number;
    /** Terminal position (zero-velocity rest point or clamped boundary). */
    end: number;
}

export interface InertiaAxisState {
    pos: number;
    velocity: number;
    done: boolean;
}

export function createInertiaAxis(
    start: number,
    velocity: number,
    deceleration: number,
    min: number,
    max: number,
): InertiaAxis {
    const a = deceleration;
    const v = velocity;
    const tStop = Math.abs(v) / a;
    // Distance travelled while decelerating to zero (magnitude).
    const stopDistance = (v * v) / (2 * a);

    if (v === 0) {
        return { start, velocity: v, deceleration: a, min, max, tEnd: 0, end: start };
    }

    if (v > 0) {
        const restPosition = start + stopDistance;

        if (restPosition >= max) {
            // The trajectory reaches `max` before (or exactly when) it stops.
            const distanceToBound = max - start;
            const discriminant = v * v - 2 * a * distanceToBound;
            const tHit = (v - Math.sqrt(Math.max(0, discriminant))) / a;

            return {
                start, velocity: v, deceleration: a, min, max,
                tEnd: Math.min(tStop, tHit), end: max,
            };
        }
        return { start, velocity: v, deceleration: a, min, max, tEnd: tStop, end: restPosition };
    }

    const restPosition = start - stopDistance;

    if (restPosition <= min) {
        // Moving negative: the first boundary hit is `min`.
        const distanceToBound = start - min;
        const speed = -v;
        const discriminant = speed * speed - 2 * a * distanceToBound;
        const tHit = (speed - Math.sqrt(Math.max(0, discriminant))) / a;

        return {
            start, velocity: v, deceleration: a, min, max,
            tEnd: Math.min(tStop, tHit), end: min,
        };
    }

    return { start, velocity: v, deceleration: a, min, max, tEnd: tStop, end: restPosition };
}

/**
 * Analytic axis state at an elapsed time. Time is monotonic session time,
 * so frame cadence never changes the reached position. Long frames that cross
 * the terminal time are clamped to the exact end position.
 */
export function evaluateInertiaAxis(axis: InertiaAxis, elapsed: number): InertiaAxisState {
    const t = Math.max(0, elapsed);

    if (t >= axis.tEnd) {
        return { pos: axis.end, velocity: 0, done: true };
    }

    const direction = axis.velocity >= 0 ? 1 : -1;
    const pos = axis.start
        + axis.velocity * t
        - 0.5 * axis.deceleration * direction * t * t;
    const velocity = axis.velocity - axis.deceleration * direction * t;

    return { pos, velocity, done: false };
}

export interface InertiaFrameState {
    x: number;
    y: number;
    velocityX: number;
    velocityY: number;
    /** Both axes have reached their terminal state at this time. */
    finished: boolean;
}

/**
 * One inertia life cycle. The owning Gesto instance drives frames and emits
 * events; the session only owns the analytic state and the last *visible*
 * (emitted) position, which is where an interruption must close.
 */
export class InertiaSession {
    public readonly seq: number;
    public readonly startTime: number;
    public readonly deceleration: number;
    public readonly bounds: InertiaOptions["bounds"];
    public readonly axisX: InertiaAxis;
    public readonly axisY: InertiaAxis;

    public lastX: number;
    public lastY: number;
    public lastVelocityX: number;
    public lastVelocityY: number;
    public status: InertiaSessionStatus = "running";

    constructor(
        seq: number,
        startTime: number,
        startX: number,
        startY: number,
        velocityX: number,
        velocityY: number,
        options: InertiaOptions,
    ) {
        this.seq = seq;
        this.startTime = startTime;
        this.deceleration = options.deceleration;
        this.bounds = options.bounds;
        this.axisX = createInertiaAxis(
            startX, velocityX, options.deceleration,
            options.bounds.left, options.bounds.right,
        );
        this.axisY = createInertiaAxis(
            startY, velocityY, options.deceleration,
            options.bounds.top, options.bounds.bottom,
        );
        this.lastX = startX;
        this.lastY = startY;
        this.lastVelocityX = velocityX;
        this.lastVelocityY = velocityY;
    }

    public evaluate(elapsed: number): InertiaFrameState {
        const xState = evaluateInertiaAxis(this.axisX, elapsed);
        const yState = evaluateInertiaAxis(this.axisY, elapsed);

        return {
            x: xState.pos,
            y: yState.pos,
            velocityX: xState.velocity,
            velocityY: yState.velocity,
            finished: xState.done && yState.done,
        };
    }
}
