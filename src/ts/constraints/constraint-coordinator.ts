import type { LayoutManager } from '../layout-manager';
import type { SizeConstraints } from './size-constraints';

/**
 * Snapshot of the constraint-driven overflow state of a layout.
 *
 * When the container's viewport cannot satisfy the aggregated minimum
 * constraints of the whole item tree, the tree is laid out at its minimum
 * required size and the container becomes scrollable.
 *
 * @public
 */
export interface ConstraintOverflowState {
    /** True when the required minimum width exceeds the viewport width. */
    readonly overflowX: boolean;
    /** True when the required minimum height exceeds the viewport height. */
    readonly overflowY: boolean;
    /** Current container viewport width in pixels. */
    readonly viewportWidth: number;
    /** Current container viewport height in pixels. */
    readonly viewportHeight: number;
    /** Aggregated minimum width of the root tree in pixels. */
    readonly requiredWidth: number;
    /** Aggregated minimum height of the root tree in pixels. */
    readonly requiredHeight: number;
}

const EPSILON = 0.5;

/**
 * Coordinates constraint aggregation with the layout sizing pipeline.
 *
 * The actual constraint math lives in the `size-constraints` module; this
 * class owns the overflow/scroll state and turns the aggregated root
 * constraints into the effective pixel box handed to the existing layout
 * algorithm.
 *
 * @internal
 */
export class ConstraintLayoutCoordinator {
    private _state: ConstraintOverflowState = {
        overflowX: false,
        overflowY: false,
        viewportWidth: 0,
        viewportHeight: 0,
        requiredWidth: 0,
        requiredHeight: 0,
    };
    private _lastEmittedKey: string | undefined;

    constructor(private readonly _layoutManager: LayoutManager) {}

    /** @internal */
    get state(): ConstraintOverflowState {
        return this._state;
    }

    /**
     * Re-resolves constraints against the container's current pixel size and
     * runs a full layout pass. Called after a component reports new
     * constraints or after a layout is loaded.
     * @internal
     */
    refresh(): void {
        if (!this._layoutManager.isInitialised) {
            return;
        }
        this._layoutManager.updateSizeFromContainer();
    }

    /**
     * Computes the effective box the tree should be laid out in for the given
     * viewport. In overflow the box is enlarged to the aggregated minimums
     * (so every panel keeps its minimum size) and the container is switched
     * to scrollable mode.
     * @internal
     */
    resolveViewport(viewportWidth: number, viewportHeight: number): {
        width: number;
        height: number;
        constraints: SizeConstraints | undefined;
        state: ConstraintOverflowState;
    } {
        const rootItem = this._layoutManager.rootItem;
        const constraints = rootItem === undefined ? undefined : rootItem.getSizeConstraints();

        const requiredWidth = constraints?.minWidth ?? 0;
        const requiredHeight = constraints?.minHeight ?? 0;

        const overflowX = constraints !== undefined && viewportWidth + EPSILON < requiredWidth;
        const overflowY = constraints !== undefined && viewportHeight + EPSILON < requiredHeight;

        const state: ConstraintOverflowState = {
            overflowX,
            overflowY,
            viewportWidth: Math.max(0, Math.round(viewportWidth)),
            viewportHeight: Math.max(0, Math.round(viewportHeight)),
            requiredWidth: Math.round(requiredWidth),
            requiredHeight: Math.round(requiredHeight),
        };

        this.applyOverflowChrome(state);

        return {
            width: overflowX ? requiredWidth : viewportWidth,
            height: overflowY ? requiredHeight : viewportHeight,
            constraints,
            state,
        };
    }

    private applyOverflowChrome(state: ConstraintOverflowState): void {
        const container = this._layoutManager.container;
        const hasOverflow = state.overflowX || state.overflowY;

        container.classList.toggle('lm_constraints_overflow', hasOverflow);
        container.classList.toggle('lm_constraints_overflow_x', state.overflowX);
        container.classList.toggle('lm_constraints_overflow_y', state.overflowY);

        // Inline styles win over application/theme stylesheets and are cleared
        // again once the viewport becomes feasible, restoring the app's CSS.
        container.style.overflowX = state.overflowX ? 'auto' : '';
        container.style.overflowY = state.overflowY ? 'auto' : '';

        this._state = state;

        const key = [
            state.overflowX,
            state.overflowY,
            state.viewportWidth,
            state.viewportHeight,
            state.requiredWidth,
            state.requiredHeight,
        ].join('|');
        if (key !== this._lastEmittedKey) {
            this._lastEmittedKey = key;
            this._layoutManager.emit('constraintOverflowChanged', state);
        }
    }
}
