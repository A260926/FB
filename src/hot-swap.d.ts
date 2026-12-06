import type { FunctionComponent } from './index';

/**
 * A stable identifier for a hook slot, shared by the old and new component
 * versions in a replacement mapping.
 */
export type HotSlotId = string;

/**
 * Positional correspondence for one stable hook slot. `from` is the hook's
 * ordinal position in the old component's call order; `to` is its ordinal
 * position in the new component's call order.
 */
export interface HotSlotPosition {
	from: number;
	to: number;
}

/**
 * Explicit caller-provided mapping of stable hook slot ids to their positions
 * in each component version. Accepted shapes:
 *
 * ```ts
 * // id -> { from: oldIndex, to: newIndex }
 * { count: { from: 0, to: 0 }, tick: { from: 2, to: 1 } }
 * // id -> [oldIndex, newIndex]
 * { count: [0, 0] }
 * // ordered entries
 * [{ id: 'count', from: 0, to: 0 }]
 * // tuples
 * [['count', 0, 0], [0, 0]]
 * ```
 *
 * Slots not referenced by the mapping are treated as removed (old positions)
 * or added (new positions).
 */
export type HotSlotMapping =
	| Record<HotSlotId, HotSlotPosition | [number, number]>
	| Array<HotSlotMappingEntry | [HotSlotId, number, number] | [number, number]>;

export interface HotSlotMappingEntry extends HotSlotPosition {
	id: HotSlotId;
}

/**
 * A report event emitted while applying a replacement.
 */
export interface HotSwapReportEvent {
	id: HotSlotId;
	type: 'replace' | 'dropped-update' | 'effect-cleanup' | 'cleanup-error';
	oldIndex?: number;
	phase?: 'layout' | 'passive';
	slotId?: HotSlotId | null;
	reason?: string;
	hook?: string;
	error?: string;
	action?: unknown;
	migrated?: number;
	added?: number;
	removed?: number;
	dropped?: number;
}

export interface HotMigrationInfo {
	id: HotSlotId;
	fromIndex: number;
	toIndex: number;
	kind: string;
}

export interface HotAddedSlot {
	toIndex: number;
}

export interface HotRemovedSlot {
	fromIndex: number;
	kind: string;
}

export interface DroppedUpdate {
	oldIndex: number;
	reason: string;
	value?: unknown;
}

export interface HotReplaceDescriptor<P = Record<string, unknown>> {
	/** Stable id of the {@link HotSwapApi.Slot} host to replace. */
	id: HotSlotId;
	/** The component function currently rendered by the slot. */
	from: FunctionComponent<P> | Function;
	/** The new component function to render. */
	to: FunctionComponent<P> | Function;
	/** Explicit stable hook-slot mapping. No source inspection is performed. */
	slots?: HotSlotMapping;
	/** Optional per-call report sink (overrides the swapper-level sink). */
	onReport?: (event: HotSwapReportEvent) => void;
}

export interface HotReplaceResult {
	ok: true;
	id: HotSlotId;
	noop?: boolean;
	migrated: HotMigrationInfo[];
	added: HotAddedSlot[];
	removed: HotRemovedSlot[];
	droppedUpdates: DroppedUpdate[];
	events: HotSwapReportEvent[];
}

export interface HotSlotRecordView {
	id: HotSlotId;
	target: Function | null;
	component: unknown;
}

export interface HotSlotProps {
	id: HotSlotId;
	/** The initial component implementation rendered when the slot mounts. */
	initial?: FunctionComponent<any> | Function;
	[key: string]: unknown;
}

export interface HotSwapOptions {
	/** Global sink for replacement report events. */
	onReport?: (event: HotSwapReportEvent) => void;
}

export interface HotSwapApi {
	/**
	 * Stable host component. Render it with a stable `id` and the initial
	 * component; `replace()` swaps the implementation behind this same
	 * mounted instance, preserving the vnode type and the whole subtree
	 * reconciliation identity.
	 */
	Slot: FunctionComponent<HotSlotProps>;
	/**
	 * Validate and apply a component replacement with explicit slot mapping.
	 * Validation failures throw {@link HotSwapError} before any state changes.
	 */
	replace<P = Record<string, unknown>>(
		descriptor: HotReplaceDescriptor<P>
	): HotReplaceResult;
	/** Restore the component and hook list from the last replacement. */
	rollback(id: HotSlotId): { ok: boolean; id: HotSlotId };
	/** Inspect the live record (tooling/tests escape hatch). */
	getSlot(id: HotSlotId): HotSlotRecordView | undefined;
	/** Drop all registered slot records. */
	dispose(): void;
}

/**
 * Error thrown when a hot replacement cannot be applied atomically.
 */
export declare class HotSwapError extends Error {
	code:
		| 'missing-id'
		| 'bad-target'
		| 'unknown-slot'
		| 'not-mounted'
		| 'stale-from'
		| 'no-hooks'
		| 'invalid-mapping'
		| 'bad-old-index'
		| 'duplicate-mapping'
		| 'no-snapshot'
		| 'no-target';
	details?: Record<string, unknown>;
	constructor(
		message: string,
		code: HotSwapError['code'],
		details?: Record<string, unknown>
	);
}

/**
 * Create an explicit opt-in hot-swap controller for a component previewer.
 * The extension is inert until this factory is called; its option hooks chain
 * transparently for all other components.
 */
export declare function createHotSwap(options?: HotSwapOptions): HotSwapApi;
