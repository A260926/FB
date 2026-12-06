/** @jsx createElement */
import {
	createElement,
	render,
	Component,
	createHotSwap,
	HotSwapError
} from 'preact';
import { createHotSwap as createHotSwapSubpath } from 'preact/hot';
import { useState, useRef, useEffect, useLayoutEffect } from 'preact/hooks';
import { act } from 'preact/test-utils';
import { describe, it, expect, beforeEach, afterEach } from 'vitest';
import { setupScratch, teardown } from '../_util/helpers';

/**
 * Tests for the explicit opt-in hot-replacement API (`createHotSwap`) and its
 * stable hook-slot mapping. The same file runs under the repository's
 * Playwright/Chromium browser project and under a jsdom verification config.
 */

/** Minimal external subscriber store used by the counter's effect slot. */
function createTickStore() {
	const listeners = new Set();
	return {
		subscribe(fn) {
			listeners.add(fn);
			return () => listeners.delete(fn);
		},
		emit() {
			listeners.forEach(fn => fn());
		},
		count() {
			return listeners.size;
		}
	};
}

/**
 * A stable keyed child shared (same function reference) by every counter
 * version. Its own state and DOM identity must survive a slot swap.
 */
function KeyedChild({ label, bag }) {
	const [clicks, setClicks] = useState(0);
	const rootRef = useRef(null);
	useEffect(() => {
		bag.childMounts = (bag.childMounts || 0) + 1;
		return () => {
			bag.childUnmounts = (bag.childUnmounts || 0) + 1;
		};
	}, []);
	return (
		<span ref={rootRef} data-kid="true" data-label={label} class="kid">
			kid:{label}:{clicks}
			<button data-kid-btn="true" onClick={() => setClicks(c => c + 1)}>
				+kid
			</button>
		</span>
	);
}

/*
 * Counter V1 hook order:
 *   0  useState(count)        -> slot id "count"
 *   1  useRef(root)           -> slot id "rootRef"
 *   2  useEffect(tick store)  -> slot id "tick"
 */
function CounterV1(props) {
	const bag = props.bag;
	const [count, setCount] = useState(0);
	const rootRef = useRef(null);
	useEffect(() => {
		bag.v1TickSetups = (bag.v1TickSetups || 0) + 1;
		const onTick = () => bag.tickEvents.push('v1-tick');
		const unsubscribe = props.store.subscribe(onTick);
		return () => {
			bag.v1TickCleanups = (bag.v1TickCleanups || 0) + 1;
			unsubscribe();
		};
	}, [props.store]);
	bag.setCountV1 = setCount;
	bag.rootRefV1 = rootRef;
	return (
		<div ref={rootRef} class="counter" data-version="v1">
			<span class="count" data-count>
				{count}
			</span>
			<button data-inc="true" onClick={() => setCount(c => c + 1)}>
				+1
			</button>
			<KeyedChild key="kid" label="stable" bag={bag} />
		</div>
	);
}

/*
 * Counter V2 reorders and grows the slot list:
 *   0  useState(count)         -> "count"   (mapped 0 -> 0)
 *   1  useState(label)         -> NEW slot "label"
 *   2  useRef(root)            -> "rootRef" (mapped 1 -> 2)
 *   3  useLayoutEffect(probe)  -> NEW slot "layoutProbe"
 *   4  useEffect(tick store)   -> "tick"    (mapped 2 -> 4)
 */
function CounterV2(props) {
	const bag = props.bag;
	const [count, setCount] = useState(0);
	const [label] = useState('v2-label');
	const rootRef = useRef(null);
	useLayoutEffect(() => {
		bag.layoutProbeRuns = (bag.layoutProbeRuns || 0) + 1;
		bag.layoutLog.push('v2-layout-setup');
		return () => bag.layoutLog.push('v2-layout-cleanup');
	}, []);
	useEffect(() => {
		bag.v2TickSetups = (bag.v2TickSetups || 0) + 1;
		bag.passiveLog.push('v2-passive-setup');
		const onTick = () => bag.tickEvents.push('v2-tick');
		const unsubscribe = props.store.subscribe(onTick);
		return () => {
			bag.v2TickCleanups = (bag.v2TickCleanups || 0) + 1;
			bag.passiveLog.push('v2-passive-cleanup');
			unsubscribe();
		};
	}, [props.store]);
	bag.setCountV2 = setCount;
	bag.rootRefV2 = rootRef;
	return (
		<div ref={rootRef} class="counter" data-version="v2" data-label={label}>
			<span class="count" data-count>
				{count}
			</span>
			<span class="label" data-label-text>
				{label}
			</span>
			<button data-inc="true" onClick={() => setCount(c => c + 1)}>
				+1
			</button>
			<KeyedChild key="kid" label="stable" bag={bag} />
		</div>
	);
}

const MAP_V1_V2 = {
	count: { from: 0, to: 0 },
	rootRef: { from: 1, to: 2 },
	tick: { from: 2, to: 4 }
};

/*
 * Counter V3 keeps count/label/rootRef, adds a bonus state and DROPS both the
 * layout probe (old index 3) and the tick effect (old index 4).
 *   0  useState(count)  -> "count"   (2 -> 0)
 *   1  useState(label)  -> "label"   (1 -> 1)
 *   2  useRef(root)     -> "rootRef" (2 -> 2)
 *   3  useState(bonus)  -> NEW slot "bonus"
 */
function CounterV3(props) {
	const bag = props.bag;
	const [count, setCount] = useState(0);
	const [label] = useState('v2-label');
	const rootRef = useRef(null);
	const [bonus] = useState(7);
	bag.setCountV3 = setCount;
	bag.rootRefV3 = rootRef;
	return (
		<div ref={rootRef} class="counter" data-version="v3" data-bonus={bonus}>
			<span class="count" data-count>
				{count}
			</span>
			<span class="label" data-label-text>
				{label}
			</span>
			<span class="bonus" data-bonus-text>
				bonus:{bonus}
			</span>
			<button data-inc="true" onClick={() => setCount(c => c + 1)}>
				+1
			</button>
			<KeyedChild key="kid" label="stable" bag={bag} />
		</div>
	);
}

const MAP_V2_V3 = {
	count: { from: 0, to: 0 },
	label: { from: 1, to: 1 },
	rootRef: { from: 2, to: 2 }
};

/* Ordering harness: V1 has two layout then two passive effect slots. */
function OrderV1({ bag }) {
	useLayoutEffect(() => {
		bag.order.push('L0-setup');
		return () => bag.order.push('L0-cleanup');
	}, []);
	useLayoutEffect(() => {
		bag.order.push('L1-setup');
		return () => bag.order.push('L1-cleanup');
	}, []);
	useEffect(() => {
		bag.order.push('P0-setup');
		return () => bag.order.push('P0-cleanup');
	}, []);
	useEffect(() => {
		bag.order.push('P1-setup');
		return () => bag.order.push('P1-cleanup');
	}, []);
	return <div data-order="v1">order</div>;
}

/* V2 keeps L0 (old 0 -> new 0) and P0 (old 2 -> new 1); L1/P1 are removed. */
function OrderV2({ bag }) {
	useLayoutEffect(() => {
		bag.order.push('L0v2-setup');
		return () => bag.order.push('L0v2-cleanup');
	}, []);
	useEffect(() => {
		bag.order.push('P0v2-setup');
		return () => bag.order.push('P0v2-cleanup');
	}, []);
	return <div data-order="v2">order</div>;
}

const MAP_ORDER = {
	l0: { from: 0, to: 0 },
	p0: { from: 2, to: 1 }
};

/* Pending-update harness: count maps across; draft slot is removed. */
function PendingV1({ bag }) {
	const [count, setCount] = useState(0);
	const [draft, setDraft] = useState('d0');
	bag.setCount = setCount;
	bag.setDraft = setDraft;
	return (
		<div data-pending="v1">
			<span data-count>{count}</span>
			<span data-draft>{draft}</span>
		</div>
	);
}

function PendingV2({ bag }) {
	const [count, setCount] = useState(0);
	const [note] = useState('new-slot');
	bag.setCountV2 = setCount;
	return (
		<div data-pending="v2">
			<span data-count>{count}</span>
			<span data-note>{note}</span>
		</div>
	);
}

const MAP_PENDING = { count: { from: 0, to: 0 } };

/* Simple single-state counter used by recovery tests. */
function SimpleCounter({ bag }) {
	const [count, setCount] = useState(0);
	const rootRef = useRef(null);
	bag.setSimpleCount = setCount;
	bag.simpleRoot = rootRef;
	return (
		<div ref={rootRef} data-simple="v1">
			<span data-simple-count>{count}</span>
		</div>
	);
}

function SimpleCounterV2({ bag }) {
	const [count] = useState(0);
	return (
		<div data-simple="v2">
			<span data-simple-count>{count}</span>
		</div>
	);
}

/* A replacement version that crashes during render after its hooks ran. */
function BrokenCounter({ bag }) {
	// Declare the same leading slots as SimpleCounter so the identity mapping
	// lines up; the render then fails before producing output.
	useState(0);
	useRef(null);
	throw new Error('boom-hot-swap');
}

class ErrorBoundary extends Component {
	constructor(props) {
		super(props);
		this.state = { error: null };
		// Core Preact keeps component refs in props; capture the instance here.
		props.bag.boundary = this;
	}
	static getDerivedStateFromError(error) {
		return { error };
	}
	componentDidCatch(error) {
		this.props.bag.caughtErrors.push(error.message);
	}
	render() {
		const { error } = this.state;
		if (error) {
			return (
				<div data-boundary="error">
					BOUNDARY:{error.message}
					<button
						data-recover="true"
						onClick={() => this.setState({ error: null })}
					>
						recover
					</button>
				</div>
			);
		}
		return this.props.children;
	}
}

function setupHarness() {
	const scratch = setupScratch('hot-swap-scratch');
	const bag = {
		order: [],
		layoutLog: [],
		passiveLog: [],
		tickEvents: [],
		reports: [],
		caughtErrors: [],
		childMounts: 0,
		childUnmounts: 0
	};
	const store = createTickStore();
	const hot = createHotSwap({
		onReport: event => bag.reports.push(event)
	});
	return { scratch, bag, store, hot };
}

describe('createHotSwap', () => {
	let scratch;
	let hot;
	let bag;
	let store;

	beforeEach(() => {
		const harness = setupHarness();
		scratch = harness.scratch;
		hot = harness.hot;
		bag = harness.bag;
		store = harness.store;
	});

	afterEach(() => {
		hot.dispose();
		teardown(scratch);
	});

	it('is exported from preact and the preact/hot subpath as the same factory', () => {
		expect(typeof createHotSwap).to.equal('function');
		expect(typeof createHotSwapSubpath).to.equal('function');
		const a = createHotSwap();
		const b = createHotSwapSubpath();
		expect(typeof a.replace).to.equal('function');
		expect(typeof b.replace).to.equal('function');
		expect(typeof a.Slot).to.equal('function');
		a.dispose();
		b.dispose();
	});

	it('preserves mapped state/ref slots, initializes added slots and keeps keyed child + DOM identity', async () => {
		await act(() =>
			render(
				<hot.Slot id="counter" initial={CounterV1} bag={bag} store={store} />,
				scratch
			)
		);

		const inc = () => scratch.querySelector('[data-inc]');
		const kidBtn = () => scratch.querySelector('[data-kid-btn]');

		await act(() => {
			for (let i = 0; i < 3; i++) inc().click();
		});
		await act(() => {
			for (let i = 0; i < 2; i++) kidBtn().click();
		});

		expect(scratch.querySelector('[data-count]').textContent).to.equal('3');
		expect(scratch.querySelector('[data-kid]').textContent).to.include(
			'kid:stable:2'
		);

		const rootEl = scratch.querySelector('.counter');
		const kidEl = scratch.querySelector('[data-kid]');
		const rootRefBefore = bag.rootRefV1;
		expect(rootRefBefore.current).to.equal(rootEl);

		let result;
		await act(() => {
			result = hot.replace({
				id: 'counter',
				from: CounterV1,
				to: CounterV2,
				slots: MAP_V1_V2
			});
		});

		// Migration plan reported explicitly, no source guessing.
		expect(result.ok).to.equal(true);
		expect(result.migrated.map(m => m.id)).to.deep.equal([
			'count',
			'rootRef',
			'tick'
		]);
		expect(result.migrated.map(m => [m.fromIndex, m.toIndex])).to.deep.equal([
			[0, 0],
			[1, 2],
			[2, 4]
		]);
		expect(result.added.map(a => a.toIndex)).to.deep.equal([1, 3]);
		expect(result.removed).to.deep.equal([]);
		expect(result.droppedUpdates).to.deep.equal([]);

		// Mapped state survived the reindex.
		expect(
			scratch.querySelector('[data-version]').getAttribute('data-version')
		).to.equal('v2');
		expect(scratch.querySelector('[data-count]').textContent).to.equal('3');
		expect(scratch.querySelector('[data-label-text]').textContent).to.equal(
			'v2-label'
		);

		// Mapped ref slot is the same ref object and still attached to the same DOM node.
		expect(bag.rootRefV2).to.equal(rootRefBefore);
		expect(bag.rootRefV2.current).to.equal(rootEl);

		// DOM identity of the swapped root and of the unchanged keyed child.
		expect(scratch.querySelector('.counter')).to.equal(rootEl);
		expect(scratch.querySelector('[data-kid]')).to.equal(kidEl);
		expect(scratch.querySelector('[data-kid]').textContent).to.include(
			'kid:stable:2'
		);
		expect(bag.childMounts).to.equal(1);
		expect(bag.childUnmounts).to.equal(0);

		// Mapped effect slot re-established under V2; old subscription cleaned up.
		expect(bag.v1TickCleanups).to.equal(1);
		expect(bag.v2TickSetups).to.equal(1);
		expect(store.count()).to.equal(1);

		await act(() => store.emit());
		expect(bag.tickEvents).to.deep.equal(['v2-tick']);

		// The live mapped dispatcher still drives the new version.
		await act(() => bag.setCountV2(c => c + 1));
		expect(scratch.querySelector('[data-count]').textContent).to.equal('4');
	});

	it('removes unmapped slots: deleted effect cleanups run and the slot is dropped', async () => {
		await act(() =>
			render(
				<hot.Slot id="counter" initial={CounterV1} bag={bag} store={store} />,
				scratch
			)
		);
		await act(() => {
			bag.setCountV1(4);
		});
		await act(() =>
			hot.replace({
				id: 'counter',
				from: CounterV1,
				to: CounterV2,
				slots: MAP_V1_V2
			})
		);
		expect(scratch.querySelector('[data-count]').textContent).to.equal('4');

		const rootEl = scratch.querySelector('.counter');
		let result;
		await act(() => {
			result = hot.replace({
				id: 'counter',
				from: CounterV2,
				to: CounterV3,
				slots: MAP_V2_V3
			});
		});

		expect(result.removed.map(r => [r.fromIndex, r.kind])).to.deep.equal([
			[3, 'useLayoutEffect'],
			[4, 'useEffect']
		]);
		expect(result.migrated.map(m => m.id)).to.deep.equal([
			'count',
			'label',
			'rootRef'
		]);

		// State preserved, new initializer created the bonus slot.
		expect(
			scratch.querySelector('[data-version]').getAttribute('data-version')
		).to.equal('v3');
		expect(scratch.querySelector('[data-count]').textContent).to.equal('4');
		expect(scratch.querySelector('[data-bonus-text]').textContent).to.equal(
			'bonus:7'
		);
		expect(scratch.querySelector('.counter')).to.equal(rootEl);
		expect(scratch.querySelector('[data-kid]')).to.not.equal(null);
		expect(bag.childUnmounts).to.equal(0);

		// Deleted layout slot cleanup ran synchronously in the commit phase;
		// deleted passive slot cleanup ran after the commit and unsubscribed.
		expect(bag.layoutLog).to.deep.equal([
			'v2-layout-setup',
			'v2-layout-cleanup'
		]);
		expect(bag.v2TickCleanups).to.equal(1);
		expect(store.count()).to.equal(0);

		// Rollback restores V2 and its mapped/removed hook slots.
		await act(() => hot.rollback('counter'));
		expect(
			scratch.querySelector('[data-version]').getAttribute('data-version')
		).to.equal('v2');
		expect(scratch.querySelector('[data-count]').textContent).to.equal('4');
		expect(scratch.querySelector('[data-bonus-text]')).to.equal(null);
		expect(bag.layoutProbeRuns).to.equal(2);
		expect(bag.v2TickSetups).to.equal(2);
		expect(store.count()).to.equal(1);
	});

	it('orders removed and reconciled layout/passive effects by commit phase', async () => {
		await act(() =>
			render(<hot.Slot id="order" initial={OrderV1} bag={bag} />, scratch)
		);
		expect(bag.order).to.deep.equal([
			'L0-setup',
			'L1-setup',
			'P0-setup',
			'P1-setup'
		]);

		bag.order.length = 0;
		await act(() =>
			hot.replace({ id: 'order', from: OrderV1, to: OrderV2, slots: MAP_ORDER })
		);

		// All layout-phase work (removed L1 cleanup, mapped L0 old cleanup and
		// new setup) completes before any passive-phase work (removed P1
		// cleanup, mapped P0 old cleanup and new setup). Within each slot the
		// old cleanup precedes the new setup.
		expect(bag.order).to.deep.equal([
			'L1-cleanup',
			'L0-cleanup',
			'L0v2-setup',
			'P1-cleanup',
			'P0-cleanup',
			'P0v2-setup'
		]);

		// The report stream carries the cleanup events with their phases.
		const cleanups = bag.reports.filter(e => e.type === 'effect-cleanup');
		expect(cleanups.map(e => [e.phase, e.oldIndex])).to.deep.equal([
			['layout', 1],
			['passive', 3]
		]);
	});

	it('preserves pending mapped updates and explicitly drops/reports unmapped ones', async () => {
		const local = setupHarness();
		try {
			await act(() =>
				render(
					<local.hot.Slot id="p" initial={PendingV1} bag={local.bag} />,
					local.scratch
				)
			);

			let result;
			await act(() => {
				// Both updates are still queued (the act drain runs after cb).
				local.bag.setCount(5);
				local.bag.setDraft('stale-draft');
				result = local.hot.replace({
					id: 'p',
					from: PendingV1,
					to: PendingV2,
					slots: MAP_PENDING
				});
			});

			// The mapped pending update was committed with the migrated slot.
			expect(
				local.scratch
					.querySelector('[data-pending]')
					.getAttribute('data-pending')
			).to.equal('v2');
			expect(local.scratch.querySelector('[data-count]').textContent).to.equal(
				'5'
			);
			expect(local.scratch.querySelector('[data-note]').textContent).to.equal(
				'new-slot'
			);

			// The unmapped pending update was discarded and reported.
			expect(result.droppedUpdates).to.have.length(1);
			expect(result.droppedUpdates[0].oldIndex).to.equal(1);
			expect(result.droppedUpdates[0].reason).to.match(/removed-slot/);
			expect(
				local.bag.reports.some(
					e =>
						e.type === 'dropped-update' &&
						e.reason === 'pending-update-on-removed-slot'
				)
			).to.equal(true);

			// A stale closure captured from the old component can no longer
			// mutate the removed slot or re-commit the old version.
			local.bag.setDraft('after-swap');
			local.bag.setDraft(d => d + '-func');
			expect(
				local.bag.reports.some(
					e => e.reason === 'stale-closure-on-removed-slot'
				)
			).to.equal(true);
			expect(local.scratch.querySelector('[data-count]').textContent).to.equal(
				'5'
			);
			expect(
				local.scratch
					.querySelector('[data-pending]')
					.getAttribute('data-pending')
			).to.equal('v2');

			// The mapped slot's dispatcher remains fully functional.
			await act(() => local.bag.setCountV2(6));
			expect(local.scratch.querySelector('[data-count]').textContent).to.equal(
				'6'
			);
		} finally {
			local.hot.dispose();
			teardown(local.scratch);
		}
	});

	it('fails atomically on invalid replacements and stays recoverable', async () => {
		await act(() =>
			render(
				<hot.Slot id="simple" initial={SimpleCounter} bag={bag} />,
				scratch
			)
		);
		await act(() => bag.setSimpleCount(2));
		expect(scratch.querySelector('[data-simple-count]').textContent).to.equal(
			'2'
		);

		const Other = () => null;

		expect(() =>
			hot.replace({ id: 'simple', from: Other, to: SimpleCounterV2, slots: {} })
		).toThrow(HotSwapError);
		try {
			hot.replace({
				id: 'simple',
				from: Other,
				to: SimpleCounterV2,
				slots: {}
			});
			throw new Error('expected stale-from failure');
		} catch (e) {
			expect(e).to.be.instanceOf(HotSwapError);
			expect(e.code).to.equal('stale-from');
		}

		expect(() =>
			hot.replace({
				id: 'simple',
				from: SimpleCounter,
				to: SimpleCounterV2,
				slots: { broken: { from: 9, to: 0 } }
			})
		).toThrow(/old hook position 9/);

		expect(() =>
			hot.replace({ id: 'missing', from: SimpleCounter, to: SimpleCounterV2 })
		).toThrow(/No HotSlot/);

		// The live component was untouched by the failed calls.
		expect(
			scratch.querySelector('[data-simple]').getAttribute('data-simple')
		).to.equal('v1');
		await act(() => bag.setSimpleCount(3));
		expect(scratch.querySelector('[data-simple-count]').textContent).to.equal(
			'3'
		);

		// A valid replacement after the failures preserves the state.
		let result;
		await act(() => {
			result = hot.replace({
				id: 'simple',
				from: SimpleCounter,
				to: SimpleCounterV2,
				slots: { count: { from: 0, to: 0 } }
			});
		});
		expect(result.ok).to.equal(true);
		expect(
			scratch.querySelector('[data-simple]').getAttribute('data-simple')
		).to.equal('v2');
		expect(scratch.querySelector('[data-simple-count]').textContent).to.equal(
			'3'
		);
	});

	it('contains a crashing replacement in an ErrorBoundary and recovers on remount', async () => {
		await act(() =>
			render(
				<ErrorBoundary bag={bag}>
					<hot.Slot id="boom" initial={SimpleCounter} bag={bag} />
				</ErrorBoundary>,
				scratch
			)
		);
		expect(scratch.querySelector('[data-simple]')).to.not.equal(null);

		await act(() =>
			hot.replace({
				id: 'boom',
				from: SimpleCounter,
				to: BrokenCounter,
				slots: { count: { from: 0, to: 0 } }
			})
		);

		// The crash is routed to the boundary instead of white-screening.
		expect(bag.caughtErrors).to.include('boom-hot-swap');
		const boundaryEl = scratch.querySelector('[data-boundary="error"]');
		expect(boundaryEl).to.not.equal(null);
		expect(boundaryEl.textContent).to.include('boom-hot-swap');
		// The boundary fallback unmounted the crashed slot instance.
		expect(hot.getSlot('boom').component).to.equal(null);

		// Resetting the boundary re-mounts the same slot id from its declared
		// initial implementation; the preview is usable again.
		await act(() => {
			bag.boundary.setState({ error: null });
		});
		expect(scratch.querySelector('[data-boundary="error"]')).to.equal(null);
		expect(scratch.querySelector('[data-simple]')).to.not.equal(null);
		expect(
			scratch.querySelector('[data-simple]').getAttribute('data-simple')
		).to.equal('v1');

		// A fresh replacement on the recovered slot works.
		await act(() =>
			hot.replace({
				id: 'boom',
				from: SimpleCounter,
				to: SimpleCounterV2,
				slots: { count: { from: 0, to: 0 } }
			})
		);
		expect(
			scratch.querySelector('[data-simple]').getAttribute('data-simple')
		).to.equal('v2');
	});

	it('does not change behavior for components that never use the swapper', async () => {
		const order = [];
		function Plain({ n }) {
			const [count, setCount] = useState(0);
			useLayoutEffect(() => {
				order.push('layout');
			}, []);
			useEffect(() => {
				order.push('passive');
			}, []);
			return (
				<div>
					<span data-plain-count>{count}</span>
					<button data-plain-inc onClick={() => setCount(c => c + n)}>
						inc
					</button>
				</div>
			);
		}

		// A swapper exists (its option chains are installed) but no Slot is
		// rendered by this tree.
		await act(() => render(<Plain n={2} />, scratch));
		expect(order).to.deep.equal(['layout', 'passive']);

		await act(() => scratch.querySelector('[data-plain-inc]').click());
		expect(scratch.querySelector('[data-plain-count]').textContent).to.equal(
			'2'
		);
	});
});
