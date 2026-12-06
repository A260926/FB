import { enqueueRender } from './component';
import options from './options';

/**
 * Explicit, opt-in hot replacement for Preact function components.
 *
 * The local previewer renders a stable {@link HotSlot} host for every
 * replaceable component. When the previewer loads a new version it calls
 * {@link createHotSwap~replace} with the old component, the new component and
 * an explicit mapping of stable hook-slot ids to the hook call positions in
 * each version. No function source is inspected: slot identity comes entirely
 * from the caller-provided mapping.
 *
 * Migration rules:
 * - mapped state/ref slots keep the very same hook state object, so their
 *   current value (including a pending `_nextValue` update) survives;
 * - unmapped positions in the new layout are filled by the hooks' own
 *   initializers on the next render;
 * - slots present in the old layout but absent from the mapping are removed:
 *   their effect cleanups run in the correct phase (layout cleanups in the
 *   commit phase, passive cleanups after paint, before the new passive
 *   effects);
 * - updates queued on removed slots are dropped and reported, and the removed
 *   slot's old dispatcher is neutralized so a stale closure can never commit
 *   the old component again.
 *
 * The slot host's vnode type never changes, so reconciliation proceeds in
 * place: unchanged keyed children and their DOM nodes keep their identity.
 *
 * The extension is inert until {@link createHotSwap} is called; the option
 * hooks it chains are transparent passthroughs for every other component.
 *
 * @module hot-swap
 */

/**
 * Symbol tagged onto a per-swapper `HotSlot` component so the shared option
 * hooks can route vnodes back to their swapper record.
 */
const HOT_SLOT_TAG = Symbol('preact.hot-slot');

/**
 * Active replacement transactions waiting for their slot's commit. The commit
 * option hook runs removed layout-effect cleanups before the hooks package's
 * own commit processing.
 * @type {Set<HotTransaction>}
 */
const transactions = new Set();

/**
 * Removed state slots whose dispatcher enqueue target (`_component`, a shared
 * mangle-map property across the core and hooks bundles) was redirected to a
 * reporting no-op, so rollback can restore the live instance.
 * @type {WeakMap<object, any>}
 */
const neutralizedComponents = new WeakMap();

let interceptorsInstalled = false;
let prevRenderHook;
let prevCommitHook;
let prevUnmountHook;

function noop() {}

/**
 * Error thrown when a hot replacement cannot be applied atomically. Nothing
 * is mutated before validation succeeds, so a failed call leaves the live
 * component fully operational.
 */
export class HotSwapError extends Error {
	/**
	 * @param {string} message
	 * @param {string} code Machine-readable failure code.
	 * @param {object} [details]
	 */
	constructor(message, code, details) {
		super(message);
		this.name = 'HotSwapError';
		this.code = code;
		if (details) this.details = details;
	}
}

/**
 * Install the single shared option-hook chain used by every swapper. The
 * chain only acts on vnodes whose type carries a {@link HOT_SLOT_TAG}; all
 * other vnodes pass through untouched.
 */
function installInterceptors() {
	if (interceptorsInstalled) return;
	interceptorsInstalled = true;

	prevRenderHook = options._render;
	prevCommitHook = options._commit;
	prevUnmountHook = options.unmount;

	// Capture the live backing component of a HotSlot before its render runs.
	// `vnode._component` is assigned by diff() before options._render fires.
	options._render = vnode => {
		const tag = vnode && vnode.type && vnode.type[HOT_SLOT_TAG];
		if (tag && typeof tag._capture === 'function') tag._capture(vnode);
		if (typeof prevRenderHook === 'function') return prevRenderHook(vnode);
	};

	// Run removed-slot layout cleanups at the start of the slot's commit,
	// before preact/hooks' _commit performs cleanup-before-setup for the
	// reconciled layout effects.
	options._commit = (root, commitQueue) => {
		for (const tx of Array.from(transactions)) {
			if (
				!tx.done &&
				((root && root._component === tx.c) ||
					(commitQueue && commitQueue.indexOf(tx.c) !== -1))
			) {
				tx.runLayoutPhase();
				tx.done = true;
				transactions.delete(tx);
			}
		}
		if (typeof prevCommitHook === 'function') {
			return prevCommitHook(root, commitQueue);
		}
	};

	// Drop the record's component reference when its Slot unmounts (an error
	// boundary swapping the subtree to a fallback, a preview close, ...).
	options.unmount = vnode => {
		const tag = vnode && vnode.type && vnode.type[HOT_SLOT_TAG];
		if (tag && typeof tag._unmount === 'function') tag._unmount(vnode);
		if (typeof prevUnmountHook === 'function') return prevUnmountHook(vnode);
	};
}

/**
 * Schedule a callback in the passive phase. Prefer the renderer's configured
 * `requestAnimationFrame` (the test-utils `act` overrides it with a flush
 * queue); otherwise mirror preact/hooks' after-paint scheduling so removed
 * passive cleanups run after commit and before the hooks' own passive flush
 * when both are queued in the same frame.
 * @param {() => void} fn
 */
function schedulePassive(fn) {
	const raf = options.requestAnimationFrame;
	if (typeof raf === 'function') {
		raf(fn);
		return;
	}
	if (typeof requestAnimationFrame === 'function') {
		requestAnimationFrame(() => setTimeout(fn, 0));
	} else {
		setTimeout(fn, 0);
	}
}

/**
 * Normalize the caller-provided slot mapping into ordered entries.
 *
 * Accepted shapes:
 * ```js
 * { count: { from: 0, to: 0 }, tick: [2, 1] }
 * [{ id: 'count', from: 0, to: 0 }, ['tick', 2, 1], [0, 0]]
 * ```
 * @param {HotSlotMapping} slots
 * @returns {Array<{id: string, fromIndex: number, toIndex: number}>}
 */
function normalizeSlots(slots) {
	const entries = [];
	if (slots == null) return entries;

	const pushEntry = (id, from, to) => {
		const fromIndex =
			typeof from === 'object' && from != null ? from.from : from;
		const toIndex = typeof to === 'object' && to != null ? to.to : to;
		entries.push({ id: String(id), fromIndex, toIndex });
	};

	if (Array.isArray(slots)) {
		for (const entry of slots) {
			if (Array.isArray(entry)) {
				if (entry.length === 2)
					pushEntry(`slot-${entry[0]}`, entry[0], entry[1]);
				else pushEntry(entry[0], entry[1], entry[2]);
			} else if (entry && typeof entry === 'object') {
				pushEntry(entry.id, entry.from, entry.to);
			}
		}
	} else if (typeof slots === 'object') {
		for (const id in slots) {
			const mapping = slots[id];
			if (Array.isArray(mapping)) pushEntry(id, mapping[0], mapping[1]);
			else if (mapping && typeof mapping === 'object')
				pushEntry(id, mapping.from, mapping.to);
		}
	}

	for (const entry of entries) {
		if (!Number.isInteger(entry.fromIndex) || entry.fromIndex < 0) {
			throw new HotSwapError(
				`Slot mapping "${entry.id}" has an invalid old index ${entry.fromIndex}.`,
				'invalid-mapping'
			);
		}
		if (!Number.isInteger(entry.toIndex) || entry.toIndex < 0) {
			throw new HotSwapError(
				`Slot mapping "${entry.id}" has an invalid new index ${entry.toIndex}.`,
				'invalid-mapping'
			);
		}
	}
	return entries;
}

/**
 * Best-effort classification of a hook slot state for reports.
 * @param {any} state
 * @returns {string}
 */
function hookKind(state) {
	if (!state || typeof state !== 'object') return 'unknown';
	// Member access (not an `in` string check) so the build's property
	// mangling renames this together with preact/hooks' own assignments.
	if (state._passive !== undefined)
		return state._passive === false ? 'useLayoutEffect' : 'useEffect';
	if (state._context !== undefined) return 'useContext';
	if (Array.isArray(state._value) && typeof state._value[1] === 'function')
		return 'useState/useReducer';
	if (typeof state._reducer === 'function') return 'useReducer';
	if (state._args !== undefined) return 'useMemo/useRef/useCallback';
	return 'hook';
}

/**
 * Effect hook states carry a `_passive` flag (true for useEffect, false for
 * useLayoutEffect) and a `_cleanup` function once their effect has run.
 * @param {any} state
 * @returns {boolean}
 */
function isEffectState(state) {
	return !!state && typeof state === 'object' && state._passive !== undefined;
}

/**
 * Build a cleanup runner for a removed effect slot. The runner invokes the
 * slot's stored cleanup exactly once and routes failures through Preact's
 * error pipeline so ErrorBoundaries can recover.
 * @param {any} state
 * @param {{id?: string, oldIndex: number}} meta
 * @param {'layout'|'passive'} phase
 * @param {(event: HotSwapReportEvent) => void} emit
 * @param {import('./internal').Component} c
 * @returns {() => void}
 */
function makeCleanupRunner(state, meta, phase, emit, c) {
	return () => {
		const cleanup = state._cleanup;
		if (typeof cleanup !== 'function') return;
		state._cleanup = undefined;
		emit({
			type: 'effect-cleanup',
			id: c.__hotSlotId || null,
			phase,
			slotId: meta.id || null,
			oldIndex: meta.oldIndex,
			hook: hookKind(state)
		});
		try {
			cleanup();
		} catch (e) {
			emit({
				type: 'cleanup-error',
				id: c.__hotSlotId || null,
				phase,
				slotId: meta.id || null,
				oldIndex: meta.oldIndex,
				error: e && e.message ? e.message : String(e)
			});
			if (typeof options._catchError === 'function') {
				options._catchError(e, c._vnode);
			} else {
				throw e;
			}
		}
	};
}

/**
 * Neutralize a removed state slot's dispatcher so a closure captured by old
 * code can no longer mutate the orphaned slot or re-commit the old component.
 *
 * Two layers:
 * - in source/non-minified graphs the slot reducer is replaced with a
 *   reporting no-op (the dispatcher's ObjectIs check then skips the enqueue);
 * - in the minified test/build graph core and hooks are separate bundles and
 *   unmapped helper names may be mangled differently, so the shared-mapped
 *   `_component` enqueue target is redirected to a reporting no-op as well.
 * @param {any} state
 * @param {number} oldIndex
 * @param {(event: HotSwapReportEvent) => void} emit
 */
function neutralizeRemovedSlot(state, oldIndex, emit) {
	if (!state || typeof state !== 'object') return;
	if (typeof state._reducer === 'function') {
		const originalReducer = state._reducer;
		state._reducer = function hotDropReducer(current, action) {
			emit({
				type: 'dropped-update',
				oldIndex,
				reason: 'stale-closure-on-removed-slot',
				action: typeof action === 'function' ? '[updater]' : action
			});
			// Delegate to the original reducer only to compute the would-be next
			// value; return the current value so nothing is applied.
			try {
				originalReducer(current, action);
			} catch (_) {
				/* the slot is gone; never let a stale update throw into old code */
			}
			return current;
		};
	}
	// Also replace the tuple dispatcher if anything still reads it directly.
	if (Array.isArray(state._value) && typeof state._value[1] === 'function') {
		const tuple = state._value;
		const originalDispatch = tuple[1];
		tuple[1] = function hotDropDispatch(action) {
			emit({
				type: 'dropped-update',
				oldIndex,
				reason: 'dispatch-on-removed-slot',
				action: typeof action === 'function' ? '[updater]' : action
			});
			// The reducer/component neutralization above makes the original
			// dispatch path a no-op; keep a reference for diagnostics.
			return originalDispatch;
		};
	}
	// Redirect the dispatcher's render-enqueue target. `_component` is in the
	// shared mangle map, so this matches the hooks bundle under minification.
	if (state._component && typeof state._component.setState === 'function') {
		neutralizedComponents.set(state, state._component);
		state._component = {
			setState() {
				emit({
					type: 'dropped-update',
					oldIndex,
					reason: 'stale-closure-on-removed-slot'
				});
			}
		};
	}
}

/**
 * Apply one replacement. All validation and migration happens synchronously
 * before the slot is re-rendered through Preact's normal render queue, so
 * queue ordering, effect phases and ErrorBoundary handling are unchanged.
 * @param {Map<string, HotRecord>} records
 * @param {(event: HotSwapReportEvent) => void} globalReport
 * @param {HotReplaceDescriptor} descriptor
 * @returns {HotReplaceResult}
 */
function replaceSlot(records, globalReport, descriptor) {
	const { id, from, to, slots, onReport } = descriptor || {};
	const events = [];
	const emit = event => {
		const full = { id, ...event };
		events.push(full);
		try {
			if (typeof onReport === 'function') onReport(full);
			else globalReport(full);
		} catch (_) {
			/* a reporter must not break replacement */
		}
	};

	if (typeof id !== 'string' || !id) {
		throw new HotSwapError(
			'replace() requires a stable slot "id".',
			'missing-id'
		);
	}
	if (typeof to !== 'function') {
		throw new HotSwapError(
			`Hot slot "${id}": "to" must be the new component function.`,
			'bad-target'
		);
	}

	const rec = records.get(id);
	if (!rec) {
		throw new HotSwapError(
			`No HotSlot registered with id "${id}". Render <hot.Slot id="${id}" initial={...} /> before replacing it.`,
			'unknown-slot'
		);
	}
	const c = rec.component;
	if (!c || !c._vnode || !c._parentDom) {
		throw new HotSwapError(
			`Hot slot "${id}" is not mounted (or was unmounted).`,
			'not-mounted'
		);
	}
	if (rec.target !== from) {
		throw new HotSwapError(
			`Refusing to replace slot "${id}": the active implementation is not the provided "from" component. Pass the currently active function as "from" (use rollback() to undo a replacement).`,
			'stale-from',
			{ active: rec.target && rec.target.name, from: from && from.name }
		);
	}
	if (from === to) {
		return {
			ok: true,
			id,
			noop: true,
			migrated: [],
			added: [],
			removed: [],
			droppedUpdates: [],
			events
		};
	}

	const plan = normalizeSlots(slots);
	const hooks = c.__hooks;
	if (!hooks || !Array.isArray(hooks._list)) {
		throw new HotSwapError(
			`Hot slot "${id}" has no hook state. Explicit slot mapping requires preact/hooks to be loaded and the slot component to use hooks.`,
			'no-hooks'
		);
	}

	const oldList = hooks._list;
	const seenOld = new Set();
	const seenNew = new Set();
	for (const entry of plan) {
		if (entry.fromIndex >= oldList.length || !oldList[entry.fromIndex]) {
			throw new HotSwapError(
				`Mapping "${entry.id}" references old hook position ${entry.fromIndex}, but "${id}" currently has ${oldList.length} hook slot(s).`,
				'bad-old-index'
			);
		}
		if (seenOld.has(entry.fromIndex)) {
			throw new HotSwapError(
				`Duplicate old hook position ${entry.fromIndex} in slot mapping.`,
				'duplicate-mapping'
			);
		}
		if (seenNew.has(entry.toIndex)) {
			throw new HotSwapError(
				`Duplicate new hook position ${entry.toIndex} in slot mapping.`,
				'duplicate-mapping'
			);
		}
		seenOld.add(entry.fromIndex);
		seenNew.add(entry.toIndex);
	}

	// Snapshot for rollback. The old array is never mutated in place: migration
	// installs a fresh dense array and moves the mapped state objects into it.
	rec.lastSnapshot = {
		from,
		to,
		oldList,
		oldPendingEffects: hooks._pendingEffects,
		plan
	};
	c.__hotSlotId = id;

	// Build the new positional list. Mapped slots keep their exact state object
	// (state/ref values and their dispatch closures). Holes are pre-filled with
	// empty slot objects so preact/hooks' pre-render list scan never meets a
	// gap; the new hooks initialize them through their normal initializers.
	const newList = [];
	/** @type {HotMigrationInfo[]} */
	const migrated = [];
	const mappedStates = new Set();
	let maxTo = -1;

	for (const entry of plan) {
		const state = oldList[entry.fromIndex];
		mappedStates.add(state);
		newList[entry.toIndex] = state;
		maxTo = Math.max(maxTo, entry.toIndex);
		migrated.push({
			id: entry.id,
			fromIndex: entry.fromIndex,
			toIndex: entry.toIndex,
			kind: hookKind(state)
		});
	}
	for (let i = 0; i <= maxTo; i++) {
		if (!newList[i]) newList[i] = {};
	}

	// Classify old slots that the mapping does not carry over: these are the
	// removed slots. Drop their pending updates (reported), neutralize stale
	// dispatchers, and collect their effect cleanups for phase-correct runs.
	/** @type {HotRemovedSlot[]} */
	const removed = [];
	/** @type {DroppedUpdate[]} */
	const droppedUpdates = [];
	const deletedStates = new Set();
	const layoutRunners = [];
	const passiveRunners = [];

	for (let i = 0; i < oldList.length; i++) {
		const state = oldList[i];
		if (!state || mappedStates.has(state)) continue;
		deletedStates.add(state);
		const meta = { oldIndex: i };
		removed.push({ fromIndex: i, kind: hookKind(state) });

		if (state._nextValue) {
			const pending = state._nextValue;
			droppedUpdates.push({
				oldIndex: i,
				reason: 'pending-update-on-removed-slot',
				value: Array.isArray(pending) ? pending[0] : pending
			});
			emit({
				type: 'dropped-update',
				oldIndex: i,
				reason: 'pending-update-on-removed-slot'
			});
			state._nextValue = undefined;
		}

		neutralizeRemovedSlot(state, i, emit);

		if (isEffectState(state)) {
			const phase = state._passive === false ? 'layout' : 'passive';
			const runner = makeCleanupRunner(state, meta, phase, emit, c);
			if (phase === 'layout') layoutRunners.push(runner);
			else passiveRunners.push(runner);
		}
	}

	// Never let the hooks' pre-render passive flush resurrect an orphaned
	// effect state from the old layout.
	if (Array.isArray(hooks._pendingEffects)) {
		hooks._pendingEffects = hooks._pendingEffects.filter(
			state => !deletedStates.has(state)
		);
	}

	// Force mapped effect slots to re-establish under the new component:
	// invalidating committed deps makes the next render install the new
	// callback; the old cleanup runs through the native commit/passive path
	// (cleanup before setup, in hook order). State/ref slots are untouched.
	for (const entry of plan) {
		const state = oldList[entry.fromIndex];
		if (isEffectState(state)) state._args = undefined;
	}

	// Commit the migration and swap the active implementation. From this point
	// every render of the stable Slot host invokes `to`; the old `from`
	// function is no longer reachable from the tree.
	hooks._list = newList;
	rec.target = to;

	const tx = {
		c,
		done: false,
		runLayoutPhase() {
			for (const run of layoutRunners) run();
		}
	};
	transactions.add(tx);
	if (passiveRunners.length) {
		schedulePassive(() => {
			for (const run of passiveRunners) run();
		});
	}

	// Re-render the slot through the same queue as setState, preserving queue
	// ordering with any updates that were already pending. enqueueRender sets
	// COMPONENT_DIRTY and pushes the instance itself.
	enqueueRender(c);

	/** @type {HotAddedSlot[]} */
	const added = [];
	for (let i = 0; i <= maxTo; i++) {
		if (!plan.some(entry => entry.toIndex === i)) added.push({ toIndex: i });
	}

	const result = {
		ok: true,
		id,
		from,
		to,
		migrated,
		added,
		removed,
		droppedUpdates,
		events
	};
	emit({
		type: 'replace',
		id,
		migrated: migrated.length,
		added: added.length,
		removed: removed.length,
		dropped: droppedUpdates.length
	});
	return result;
}

/**
 * Undo the most recent successful {@link createHotSwap~replace} for a slot:
 * restore the previous component and its original hook list. Effect slots
 * added by the forward replacement are cleaned up through the same phase-aware
 * transaction path.
 * @param {Map<string, HotRecord>} records
 * @param {string} id
 * @returns {{ok: boolean, id: string}}
 */
function rollbackSlot(records, id) {
	const rec = records.get(id);
	if (!rec)
		throw new HotSwapError(
			`No HotSlot registered with id "${id}".`,
			'unknown-slot'
		);
	const snapshot = rec.lastSnapshot;
	if (!snapshot) {
		throw new HotSwapError(
			`Slot "${id}" has no replacement to roll back.`,
			'no-snapshot'
		);
	}
	const c = rec.component;
	const hooks = c && c.__hooks;
	if (!c || !hooks || !Array.isArray(hooks._list)) {
		throw new HotSwapError(`Hot slot "${id}" is not mounted.`, 'not-mounted');
	}

	const restoredStates = new Set(snapshot.oldList.filter(Boolean));
	const layoutRunners = [];
	const passiveRunners = [];

	// Clean up slots that only existed in the forward (new) layout: any
	// current effect state not belonging to the restored list is a new slot.
	for (let i = 0; i < hooks._list.length; i++) {
		const state = hooks._list[i];
		if (!state || restoredStates.has(state) || !isEffectState(state)) continue;
		const phase = state._passive === false ? 'layout' : 'passive';
		const runner = makeCleanupRunner(
			state,
			{ oldIndex: i },
			phase,
			() => {},
			c
		);
		if (phase === 'layout') layoutRunners.push(runner);
		else passiveRunners.push(runner);
	}

	// Restore the original positional list and implementation.
	hooks._list = snapshot.oldList;
	hooks._pendingEffects = [];
	c._renderCallbacks = [];
	rec.target = snapshot.from;
	for (const state of snapshot.oldList) {
		const originalComponent = neutralizedComponents.get(state);
		if (originalComponent) {
			state._component = originalComponent;
			neutralizedComponents.delete(state);
		}
		if (isEffectState(state)) state._args = undefined;
	}

	const tx = {
		c,
		done: false,
		runLayoutPhase() {
			for (const run of layoutRunners) run();
		}
	};
	transactions.add(tx);
	if (passiveRunners.length) {
		schedulePassive(() => {
			for (const run of passiveRunners) run();
		});
	}

	enqueueRender(c);
	rec.lastSnapshot = null;
	return { ok: true, id };
}

/**
 * Create an explicit hot-swap controller for one previewer.
 *
 * @example
 * ```jsx
 * const hot = createHotSwap({ onReport: e => log.push(e) });
 * render(<hot.Slot id="counter" initial={CounterV1} />, container);
 *
 * hot.replace({
 *   id: 'counter',
 *   from: CounterV1,
 *   to: CounterV2,
 *   slots: { count: { from: 0, to: 0 }, tick: { from: 2, to: 1 } }
 * });
 * ```
 *
 * @param {Object} [swapperOptions]
 * @param {(event: HotSwapReportEvent) => void} [swapperOptions.onReport] Global
 *   sink for replacement reports (dropped updates, cleanups, errors).
 * @returns {HotSwapApi}
 */
export function createHotSwap(swapperOptions) {
	const globalReport = (swapperOptions && swapperOptions.onReport) || noop;
	/** @type {Map<string, HotRecord>} */
	const records = new Map();
	// The option _render hook fires before HotSlot's first render creates the
	// record, so buffer the freshly instantiated backing component by id.
	/** @type {Map<string, import('./internal').Component>} */
	const pendingComponents = new Map();
	installInterceptors();

	/**
	 * Stable host component for one replaceable slot. Render it with a stable
	 * `id` and the initial component as `initial`; all later swaps target the
	 * same mounted instance.
	 * @param {Record<string, any>} props
	 * @param {any} context
	 */
	function HotSlot(props, context) {
		const id = props.id;
		let rec = records.get(id);
		if (!rec) {
			rec = {
				id,
				target: props.initial,
				component: pendingComponents.get(id) || null,
				lastSnapshot: null
			};
			pendingComponents.delete(id);
			records.set(id, rec);
		}
		if (rec.target == null && props.initial != null) rec.target = props.initial;
		if (typeof rec.target !== 'function') {
			throw new HotSwapError(
				`Hot slot "${id}" has no component implementation: pass "initial" to <HotSlot id="${id}" initial={Component} />.`,
				'no-target'
			);
		}
		// Invoke the active version as the slot's render body. Hooks called by
		// that version register against this stable slot instance.
		return rec.target(props, context);
	}
	HotSlot.displayName = 'HotSlot';

	const api = {
		Slot: HotSlot,
		/** @param {HotReplaceDescriptor} descriptor */
		replace(descriptor) {
			return replaceSlot(records, globalReport, descriptor);
		},
		/** @param {string} id */
		rollback(id) {
			return rollbackSlot(records, id);
		},
		/**
		 * Tooling/test escape hatch: inspect the live record for a slot.
		 * @param {string} id
		 */
		getSlot(id) {
			const rec = records.get(id);
			return rec
				? { id: rec.id, target: rec.target, component: rec.component }
				: undefined;
		},
		/** Remove all records. The shared option hooks stay installed and
		 * remain transparent for any other swapper. */
		dispose() {
			records.clear();
			pendingComponents.clear();
		}
	};

	HotSlot[HOT_SLOT_TAG] = {
		/** @param {import('./internal').VNode} vnode */
		_capture(vnode) {
			const id = vnode.props.id;
			const c = vnode._component;
			const rec = records.get(id);
			if (!rec) {
				pendingComponents.set(id, c);
				return;
			}
			if (rec.component !== c) {
				// A fresh Slot instance mounted for this id (the previous one
				// was unmounted, e.g. by an ErrorBoundary fallback): start the
				// new instance from the declared initial implementation.
				rec.component = c;
				if (typeof vnode.props.initial === 'function') {
					rec.target = vnode.props.initial;
					rec.lastSnapshot = null;
				}
			}
		},
		/** @param {import('./internal').VNode} vnode */
		_unmount(vnode) {
			const rec = records.get(vnode.props.id);
			if (rec && rec.component === vnode._component) rec.component = null;
		}
	};

	return api;
}

/**
 * @typedef {Object} HotRecord
 * @property {string} id
 * @property {Function | null} target
 * @property {import('./internal').Component | null} component
 * @property {null | {from: Function, to: Function, oldList: any[], oldPendingEffects: any[], plan: any[]}} lastSnapshot
 */

/**
 * @typedef {Object} HotTransaction
 * @property {import('./internal').Component} c
 * @property {boolean} done
 * @property {() => void} runLayoutPhase
 */

/**
 * @typedef {Object} HotMigrationInfo
 * @property {string} id
 * @property {number} fromIndex
 * @property {number} toIndex
 * @property {string} kind
 */

/**
 * @typedef {Object} HotAddedSlot
 * @property {number} toIndex
 */

/**
 * @typedef {Object} HotRemovedSlot
 * @property {number} fromIndex
 * @property {string} kind
 */

/**
 * @typedef {Object} DroppedUpdate
 * @property {number} oldIndex
 * @property {string} reason
 * @property {any} [value]
 */

/**
 * @typedef {Object} HotSwapReportEvent
 * @property {string} id
 * @property {string} type
 * @property {number} [oldIndex]
 * @property {number} [phase]
 * @property {string} [slotId]
 * @property {string} [reason]
 * @property {string} [hook]
 * @property {string} [error]
 */

/**
 * @typedef {Object} HotReplaceResult
 * @property {boolean} ok
 * @property {string} id
 * @property {boolean} [noop]
 * @property {HotMigrationInfo[]} migrated
 * @property {HotAddedSlot[]} added
 * @property {HotRemovedSlot[]} removed
 * @property {DroppedUpdate[]} droppedUpdates
 * @property {HotSwapReportEvent[]} events
 */

/**
 * @typedef {Object} HotReplaceDescriptor
 * @property {string} id
 * @property {Function} from
 * @property {Function} to
 * @property {HotSlotMapping} [slots]
 * @property {(event: HotSwapReportEvent) => void} [onReport]
 */

/**
 * @typedef {Record<string, {from: number, to: number} | [number, number]> | Array<{id: string, from: number, to: number} | [string, number, number] | [number, number]>} HotSlotMapping
 */

/**
 * @typedef {Object} HotSwapApi
 * @property {import('./index').FunctionComponent<{id: string, initial?: Function}>} Slot
 * @property {(descriptor: HotReplaceDescriptor) => HotReplaceResult} replace
 * @property {(id: string) => {ok: boolean, id: string}} rollback
 * @property {(id: string) => {id: string, target: Function, component: any} | undefined} getSlot
 * @property {() => void} dispose
 */
