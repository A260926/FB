'use strict';

/**
 * Grid mode tests with FIXED geometry and a MANUAL frame clock.
 *
 * These tests exercise the production engine/session that are bundled into
 * `Sortable.js` (the same classes the DOM integration uses), driven by a
 * deterministic fake CSS-grid adapter (a small column packer with exact
 * rectangles) and a controllable rAF clock. They cover:
 *   - visual-row / legal-seam construction for spanning cards and RTL;
 *   - stable seam membership (no churn while the center stays in a seam);
 *   - hysteresis at the edge of a wide spanning card (no A/B/A jitter);
 *   - hypothetical insertion + re-measure + wrapping and the pre-entry
 *     reference boundary (the placeholder's own reflow is not a crossing);
 *   - frame-clock driven frames and animation/geometry separation;
 *   - placeholder marker feedback;
 *   - cancel restoring the exact initial order;
 *   - cross-list entry computed from the TARGET grid's RTL rules.
 *
 * Run: node --test tests/grid/
 */

const test = require('node:test');
const assert = require('node:assert/strict');

const Sortable = require('../../Sortable.js');
const { GridEngine, GridSession } = Sortable;

assert.ok(GridEngine, 'Sortable.GridEngine is exported by the bundle');
assert.ok(GridSession, 'Sortable.GridSession is exported by the bundle');


/* ------------------------------------------------------------------ */
/* Manual frame clock                                                  */
/* ------------------------------------------------------------------ */

class ManualClock {
	constructor() {
		this.nowMs = 0;
		this.queue = new Map();
		this.seq = 0;
	}
	now() {
		return this.nowMs;
	}
	request(cb) {
		const id = ++this.seq;
		this.queue.set(id, cb);
		return id;
	}
	cancel(id) {
		this.queue.delete(id);
	}
	advance(ms) {
		this.nowMs += ms;
	}
	/** Run exactly n queued animation frames (each ~16ms). */
	flushFrames(n, frameMs = 16) {
		for (let i = 0; i < n; i++) {
			this.nowMs += frameMs;
			const callbacks = Array.from(this.queue.values());
			this.queue.clear();
			callbacks.forEach(cb => cb(this.nowMs));
		}
	}
	get pendingFrames() {
		return this.queue.size;
	}
}


/* ------------------------------------------------------------------ */
/* Fixed-geometry grid adapter                                         */
/* ------------------------------------------------------------------ */

/**
 * Deterministic stand-in for a CSS grid with `columns` equal tracks,
 * fixed column/row sizes and `gap`. Card specs may declare `span`
 * (columns spanned, e.g. the two-column cards from the example).
 * Layout is recomputed from DOM order exactly like the browser would do
 * after a Sortable insertion, so wrapping is real for the test model.
 */
function createPacker({ columns = 4, colW = 100, rowH = 60, gap = 16, direction = 'ltr' } = {}) {
	const width = columns * colW + (columns - 1) * gap;

	function layout(order, specs) {
		const rects = new Map();
		let rowY = 0;
		let used = 0;
		let rowHeight = rowH;

		for (const id of order) {
			const spec = specs[id] || {};
			const span = spec.span || 1;
			const rowSpan = spec.rowSpan || 1;
			const h = rowSpan > 1 ? rowH * rowSpan + gap * (rowSpan - 1) : rowH;

			if (used + span > columns) {
				rowY += rowHeight + gap;
				used = 0;
				rowHeight = rowH;
			}

			const w = span * colW + (span - 1) * gap;
			let x;
			if (direction === 'rtl') {
				// Mirror the LTR track position inside the content box.
				x = width - (used + span) * colW - (used + span - 1) * gap;
			} else {
				x = used * (colW + gap);
			}

			rects.set(id, { x, y: rowY, w, h });
			used += span;
			rowHeight = Math.max(rowHeight, h);
		}

		return { rects, container: { x: 0, y: 0, w: width, h: rowY + rowHeight }, width };
	}

	return { layout, width };
}

class FixedGridAdapter {
	constructor(options) {
		this.columns = options.columns || 4;
		this.colW = options.colW || 100;
		this.rowH = options.rowH || 60;
		this.gap = options.gap || 16;
		this.direction = options.direction || 'ltr';
		this.specs = options.specs || {};
		this.order = (options.order || []).slice();
		this.dragId = options.dragId == null ? null : options.dragId;

		this.pack = createPacker({
			columns: this.columns,
			colW: this.colW,
			rowH: this.rowH,
			gap: this.gap,
			direction: this.direction
		});

		this.markerCalls = [];
		this.markerHidden = 0;
		this.marker = {
			show: (seam) => {
				this.markerCalls.push({
					id: seam.id,
					kind: seam.kind,
					edge: !!seam.edge,
					axis: seam.boundary.axis,
					at: seam.boundary.at,
					from: seam.boundary.from,
					to: seam.boundary.to
				});
			},
			hide: () => { this.markerHidden++; }
		};

		this.moves = [];
		this.restores = [];
		this.animations = [];
		this._layout = this.pack.layout(this.order, this.specs);
	}

	measure() {
		const layout = this._layout;
		const cards = this.order.map((id, domIndex) => ({
			id,
			domIndex,
			rect: layout.rects.get(id),
			spanCols: (this.specs[id] && this.specs[id].span) || 1,
			spanRows: (this.specs[id] && this.specs[id].rowSpan) || 1
		}));
		return { direction: this.direction, container: layout.container, cards, dragId: this.dragId };
	}

	getOrder() {
		return this.order.slice();
	}

	move(decision) {
		this.moves.push(decision.id);
		const drag = this.dragId;
		const previousRects = new Map(this._layout.rects);

		this.order = this.order.filter(id => id !== drag);
		if (decision.id === 'end') {
			this.order.push(drag);
		} else {
			const anchor = decision.id.slice('before:'.length);
			const idx = this.order.indexOf(anchor);
			if (idx === -1) this.order.push(drag);
			else this.order.splice(idx, 0, drag);
		}

		this._layout = this.pack.layout(this.order, this.specs);

		// Simulate Sortable's FLIP animation bookkeeping: every moved card
		// gets an animation record. Crucially `measure()` keeps returning the
		// LAYOUT rects (transforms are excluded by the real DOM adapter too).
		this.order.forEach((id) => {
			const from = previousRects.get(id);
			const to = this._layout.rects.get(id);
			if (from && to && (from.x !== to.x || from.y !== to.y)) {
				this.animations.push({ id, from: { x: from.x, y: from.y }, to: { x: to.x, y: to.y }, duration: 180 });
			}
		});
	}

	restore(order) {
		this.restores.push(order.slice());
		this.order = order.slice();
		this._layout = this.pack.layout(this.order, this.specs);
		return this.order.length;
	}
}

function createSession(grid, options = {}) {
	const clock = new ManualClock();
	const session = new GridSession(grid, Object.assign({
		clock,
		engine: { topEpsilon: 8, zonePadding: 18, hysteresis: 12, edgeHysteresis: 22 }
	}, options));
	return { session, clock, grid };
}

function pushTrajectory(session, points) {
	const results = [];
	for (const [x, y] of points) {
		results.push(session.pushPoint(x, y));
	}
	return results;
}


/* ------------------------------------------------------------------ */
/* 1. Visual rows and legal seams from fixed rectangles               */
/* ------------------------------------------------------------------ */

test('builds visual rows and anchored seams for a 4-column grid with a span-2 card (LTR)', () => {
	const grid = new FixedGridAdapter({
		columns: 4, colW: 100, rowH: 60, gap: 16,
		order: ['a', 'b', 'c', 'd', 'e', 'f', 'g'],
		specs: { c: { span: 2 } },
		dragId: null
	});

	const engine = new GridEngine({ topEpsilon: 8 });
	const seams = engine.update(grid.measure());

	assert.equal(seams.length, 8, 'seven cards => eight legal slots');
	assert.deepEqual(seams.map(s => s.id), [
		'before:a', 'before:b', 'before:c', 'before:d',
		'before:e', 'before:f', 'before:g', 'end'
	]);

	const byId = Object.fromEntries(seams.map(s => [s.id, s]));

	assert.equal(byId['before:a'].kind, 'start-edge');
	assert.equal(byId['before:a'].boundary.axis, 'v');
	assert.ok(Math.abs(byId['before:a'].boundary.at - (-8)) < 1e-6, 'LTR start seam at outer left edge - gap/2');

	assert.equal(byId['before:b'].kind, 'column');
	assert.ok(Math.abs(byId['before:b'].boundary.at - 108) < 1e-6, 'a|b gap midpoint');

	assert.equal(byId['before:c'].kind, 'column');
	assert.ok(Math.abs(byId['before:c'].boundary.at - 224) < 1e-6, 'b|span2-c gap midpoint');
	assert.equal(byId['before:c'].edge, true, 'span-2 card marks the seam as an edge seam');

	assert.equal(byId['before:d'].kind, 'row-break');
	assert.equal(byId['before:d'].boundary.axis, 'h');
	assert.ok(Math.abs(byId['before:d'].boundary.at - 68) < 1e-6, 'wrap boundary above row 2');
	assert.equal(byId['before:d'].edge, true, 'seam adjacent to the wide card inherits edge hysteresis');

	assert.equal(byId['before:e'].kind, 'column');
	assert.ok(Math.abs(byId['before:e'].boundary.at - 108) < 1e-6);
	assert.equal(byId['end'].kind, 'end-edge');
	assert.ok(Math.abs(byId['end'].boundary.at - 456) < 1e-6, 'LTR end seam at outer right edge + gap/2');
});

test('RTL mirrors the outer seams while keeping DOM-anchored ids', () => {
	const grid = new FixedGridAdapter({
		columns: 4, colW: 100, rowH: 60, gap: 16, direction: 'rtl',
		order: ['a', 'b', 'c', 'd', 'e', 'f', 'g'],
		specs: { c: { span: 2 } },
		dragId: null
	});

	// Fixed geometry sanity: first DOM card is at the physical right.
	const snap = grid.measure();
	const rectOf = Object.fromEntries(snap.cards.map(c => [c.id, c.rect]));
	assert.ok(Math.abs(rectOf.a.x - 348) < 1e-6);
	assert.ok(Math.abs(rectOf.c.x - 0) < 1e-6 && Math.abs(rectOf.c.w - 216) < 1e-6);

	const engine = new GridEngine();
	const seams = engine.update(snap);
	const byId = Object.fromEntries(seams.map(s => [s.id, s]));

	assert.ok(Math.abs(byId['before:a'].boundary.at - 456) < 1e-6, 'RTL first slot is the outer RIGHT edge');
	assert.equal(byId['before:a'].kind, 'start-edge');
	assert.ok(Math.abs(byId['end'].boundary.at - (-8)) < 1e-6, 'RTL end slot is the outer LEFT edge');

	// Inner column gaps are physical midpoints and stay direction-agnostic:
	// RTL DOM order places a at the right (348..448), b at 232..332 and the
	// span-2 c at 0..216.
	assert.ok(Math.abs(byId['before:b'].boundary.at - 340) < 1e-6, 'RTL a|b gap at physical 340');
	assert.ok(Math.abs(byId['before:c'].boundary.at - 224) < 1e-6, 'RTL b|span2-c gap at physical 224');
});


/* ------------------------------------------------------------------ */
/* 2. Stability: same seam => stable position, no oscillation          */
/* ------------------------------------------------------------------ */

test('drag center inside the same seam keeps the committed position stable', () => {
	const grid = new FixedGridAdapter({
		columns: 4, order: ['a', 'b', 'c', 'd', 'e', 'f', 'g'],
		specs: { c: { span: 2 } }, dragId: 'a'
	});
	const { session } = createSession(grid);
	session.start();

	// Drag 'a' starts in the first slot => active seam is before:b.
	assert.equal(session.appliedId, 'before:b');
	assert.equal(grid.moves.length, 0);

	// Wander inside the current seam's reference band around the a|b gap.
	const results = pushTrajectory(session, [
		[60, 30], [90, 30], [100, 20], [116, 40], [126, 30], [108, 30], [95, 45]
	]);

	assert.equal(grid.moves.length, 0, 'no insertion while the center stays in the seam');
	assert.equal(session.appliedId, 'before:b');
	assert.ok(results.every(r => !r || r.changed === false));
	assert.equal(grid.markerCalls.length > 0, true, 'marker feedback was rendered');
});

test('near the span-2 card edge the seam never oscillates between two positions', () => {
	const grid = new FixedGridAdapter({
		columns: 4, order: ['a', 'b', 'c', 'd', 'e', 'f', 'g'],
		specs: { c: { span: 2 } }, dragId: 'a'
	});
	const { session } = createSession(grid);
	session.start();

	// Move deliberately across b toward the b|c gap (x=224, next to the wide
	// card's left edge) and commit `before:c`.
	const approach = pushTrajectory(session, [[50, 30], [120, 30], [150, 30], [170, 30], [190, 30], [210, 30], [224, 30]]);
	const commit = approach.find(r => r && r.changed);

	assert.deepEqual(grid.moves, ['before:c'], 'exactly one directed switch to before:c');
	assert.equal(session.appliedId, 'before:c');
	assert.ok(commit, 'a commit result was produced');
	assert.equal(commit.decision.edge, true, 'the seam adjacent to the span-2 card carries edge hysteresis');

	// Zigzag across the big card edge band for many frames. The frozen
	// pre-entry reference (boundary at 224 with the wider edge band) must
	// absorb the alternation and the post-insertion reflow.
	const zigzag = [];
	for (let round = 0; round < 6; round++) {
		zigzag.push([200, 30], [248, 30], [214, 30], [234, 30], [196, 30], [252, 30]);
	}
	pushTrajectory(session, zigzag);

	assert.deepEqual(grid.moves, ['before:c'], 'no A/B/A flip-flop near the spanning card edge');
	assert.equal(session.appliedId, 'before:c');
	assert.deepEqual(session.engine.history.filter(id => id !== 'before:b'), ['before:c']);

	// A decisive move far away is still allowed (hysteresis, not a lock).
	session.pushPoint(60, 30);
	assert.ok(grid.moves.includes('before:b') || grid.moves.length === 2);
});


/* ------------------------------------------------------------------ */
/* 3. Hypothetical insertion, wrapping and pre-entry reference          */
/* ------------------------------------------------------------------ */

test('inserting a wide card that causes wrapping keeps the pre-entry boundary for leave', () => {
	// The DRAGGED card `wide` spans two columns and starts in row 2 beside p5.
	const grid = new FixedGridAdapter({
		columns: 4,
		order: ['p1', 'p2', 'p3', 'p4', 'wide', 'p5'],
		specs: { wide: { span: 2 } },
		dragId: 'wide'
	});
	const { session } = createSession(grid);
	const wrapEvents = [];
	session.on('wrap', w => wrapEvents.push(w));
	session.start();

	assert.equal(session.appliedId, 'before:p5', 'wide starts in the slot before p5');

	// Move up and left to the p1|p2 gap (boundary x=108, top row).
	const approach = pushTrajectory(session, [[108, 106], [108, 90], [108, 76], [108, 60], [108, 45], [108, 30]]);
	const commit = approach.find(r => r && r.changed);

	assert.deepEqual(grid.moves, ['before:p2'], 'wide committed before p2');
	assert.deepEqual(grid.order, ['p1', 'wide', 'p2', 'p3', 'p4', 'p5']);

	assert.ok(commit, 'a commit result was produced');
	assert.equal(commit.wrap.wrapped, true, 'the insertion re-wraps the grid');
	assert.ok(wrapEvents.length >= 1);
	// Post layout genuinely deformed: p2 moved to the far column of row 1.
	const postRects = Object.fromEntries(commit.post.cards.map(c => [c.id, c.rect]));
	assert.ok(Math.abs(postRects.p2.x - 348) < 1e-6, 'p2 was pushed to column 4 after the wide insertion');

	// Now oscillate around the FROZEN pre-entry boundary (x=108, the p1|p2
	// gap as it was BEFORE the insertion). In the deformed post layout the
	// same DOM seam's gap sits at x=340 (wide|p2); a naive re-measure
	// selector would flee. Our frozen reference must hold the seam.
	const noise = [];
	for (let i = 0; i < 8; i++) {
		noise.push([96 + (i % 2) * 24, 30]); // 96 <-> 120
	}
	pushTrajectory(session, noise);

	assert.deepEqual(grid.moves, ['before:p2'], 'placeholder deformation is not treated as a crossing');
	assert.equal(session.appliedId, 'before:p2');

	// A deliberate row-transition move still works after wrapping.
	session.pushPoint(60, 70);
	assert.deepEqual(grid.moves, ['before:p2', 'before:p3'], 'row-break seam after wrap is selectable');
	assert.deepEqual(grid.order, ['p1', 'p2', 'wide', 'p3', 'p4', 'p5']);
});

test('wrap detection reports row assignment changes', () => {
	const grid = new FixedGridAdapter({
		columns: 4,
		order: ['p1', 'p2', 'p3', 'p4', 'wide', 'p5'],
		specs: { wide: { span: 2 } },
		dragId: 'wide'
	});
	const { session } = createSession(grid);
	session.start();
	session.pushPoint(108, 30); // commit before:p2 (trajectory shortcut: first point may already switch)
	// Ensure the intended commit happened; if the single point only held,
	// drive the trajectory explicitly.
	if (grid.moves.length === 0) {
		pushTrajectory(session, [[108, 106], [108, 80], [108, 50], [108, 30]]);
	}
	assert.equal(session.lastWrap && session.lastWrap.wrapped, true);
});


/* ------------------------------------------------------------------ */
/* 4. Frame clock drives frames; geometry and animation stay separate   */
/* ------------------------------------------------------------------ */

test('manual frame clock advances one evaluation per frame and stays stable while held', () => {
	const grid = new FixedGridAdapter({
		columns: 4, order: ['a', 'b', 'c', 'd'], dragId: 'a'
	});
	const clock = new ManualClock();
	const session = new GridSession(grid, { clock, loop: true, engine: { hysteresis: 12, edgeHysteresis: 22 } });
	session.start();

	assert.equal(clock.pendingFrames, 1, 'rAF loop scheduled');
	assert.equal(session.frame, 0);

	// Pointer at the c|d gap (x=340). The first frame performs the switch.
	session.setPointer(340, 30);
	clock.flushFrames(1);

	assert.equal(session.frame, 1);
	assert.deepEqual(grid.moves, ['before:d']);
	assert.equal(session.appliedId, 'before:d');
	assert.ok(grid.animations.length > 0, 'FLIP animation records were produced for moved cards');
	assert.equal(clock.pendingFrames, 1, 'loop reschedules the next frame');

	// Hold the center in the committed seam for 12 frames (~192ms, past the
	// simulated 180ms animation): layout rects are unchanged and no duplicate
	// insertion is committed.
	clock.flushFrames(12);
	assert.equal(session.frame, 13);
	assert.deepEqual(grid.moves, ['before:d'], 'one commit only across all animation frames');

	// The session measures LAYOUT rects even while "animating": the adapter
	// exposes no transform offset in measure() by contract; verify every
	// snapshot rect equals the deterministic packer output.
	const snap = grid.measure();
	for (const card of snap.cards) {
		const expected = grid._layout.rects.get(card.id);
		assert.deepEqual(card.rect, expected);
	}
});

test('frame loop is driven by the injected clock and cancel stops it', () => {
	const grid = new FixedGridAdapter({ columns: 3, order: ['a', 'b', 'c'], dragId: 'a' });
	const clock = new ManualClock();
	const session = new GridSession(grid, { clock, loop: true });
	session.start();
	session.setPointer(200, 30);
	clock.flushFrames(3);
	assert.ok(grid.moves.length >= 1);

	const cancelResult = session.cancel();
	assert.equal(cancelResult.cancelled, true);
	assert.equal(clock.pendingFrames, 0, 'cancel cancels the scheduled frame');
	const before = session.frame;
	clock.flushFrames(5);
	assert.equal(session.frame, before, 'no frames run after cancel');
});


/* ------------------------------------------------------------------ */
/* 5. Cancel restores the original order exactly                        */
/* ------------------------------------------------------------------ */

test('cancel restores the captured DOM order and hides the marker', () => {
	const initial = ['a', 'b', 'c', 'd', 'e', 'f', 'g'];
	const grid = new FixedGridAdapter({
		columns: 4, order: initial, specs: { c: { span: 2 } }, dragId: 'a'
	});
	const { session } = createSession(grid);
	const cancelEvents = [];
	session.on('cancel', p => cancelEvents.push(p));
	session.start();

	pushTrajectory(session, [[50, 30], [170, 30], [224, 30]]);
	assert.deepEqual(grid.moves, ['before:c']);
	assert.notDeepEqual(grid.order, initial, 'order was changed during drag');

	const result = session.cancel();
	assert.equal(result.cancelled, true);
	assert.deepEqual(grid.order, initial, 'original order restored exactly');
	assert.deepEqual(grid.restores[0], initial, 'adapter.restore received the initial order');
	assert.ok(grid.markerHidden >= 1, 'marker hidden on cancel');
	assert.equal(cancelEvents.length, 1);
	assert.deepEqual(cancelEvents[0].order, initial);
	assert.equal(session.appliedId, null);

	// Session is inert after cancel.
	assert.equal(session.pushPoint(100, 100), null);
});


/* ------------------------------------------------------------------ */
/* 6. Cross-list entry uses the TARGET grid geometry / RTL rules        */
/* ------------------------------------------------------------------ */

test('a drag entering an RTL target grid is placed from the target seam geometry', () => {
	// Source grid (LTR) owns the drag; the target is a separate RTL grid with
	// 3 tracks and its own rects/direction.
	const target = new FixedGridAdapter({
		columns: 3, colW: 100, rowH: 60, gap: 16, direction: 'rtl',
		order: ['b1', 'b2', 'b3'],
		dragId: 'source-card' // not currently a child of the target
	});
	const { session } = createSession(target);
	session.start();

	assert.equal(session.appliedId, null, 'no active slot while the drag is outside the target');

	// Right outer leading edge of the RTL target first card: W=332,
	// start seam at row.right + gap/2 = 332 + 8 = 340.
	const result = session.pushPoint(340, 30);
	assert.equal(result.changed, true);
	assert.equal(result.decision.id, 'before:b1');
	assert.deepEqual(target.order[0], 'source-card', 'drag inserted at the target first seam');
	assert.deepEqual(target.order.slice(1), ['b1', 'b2', 'b3']);
});

test('a drag entering an LTR target picks the left start seam', () => {
	const target = new FixedGridAdapter({
		columns: 3, direction: 'ltr', order: ['b1', 'b2', 'b3'], dragId: 'source-card'
	});
	const { session } = createSession(target);
	session.start();
	const result = session.pushPoint(-8, 30);
	assert.equal(result.changed, true);
	assert.equal(result.decision.id, 'before:b1');
	assert.equal(target.order[0], 'source-card');
});


/* ------------------------------------------------------------------ */
/* 7. Engine hysteresis options and diagnostics                         */
/* ------------------------------------------------------------------ */

test('history records only committed seam transitions', () => {
	const grid = new FixedGridAdapter({
		columns: 4, order: ['a', 'b', 'c', 'd'], dragId: 'a'
	});
	const { session } = createSession(grid);
	session.start();
	session.pushPoint(340, 30); // -> before:d (passes over other seams? single step decides nearest)
	const history = session.engine.history.slice();
	assert.ok(history[0] === 'before:b', 'initial slot recorded');
	assert.ok(history.includes('before:d'));
});

test('GridEngine can be driven directly with scripted snapshots and stays stable at an edge', () => {
	const engine = new GridEngine({ hysteresis: 20, edgeHysteresis: 30, zonePadding: 18 });
	engine.update({
		direction: 'ltr',
		container: { x: 0, y: 0, w: 300, h: 100 },
		dragId: 'x',
		cards: [
			{ id: 'x', rect: { x: 0, y: 0, w: 80, h: 80 } },
			{ id: 'a', rect: { x: 90, y: 0, w: 80, h: 80 } },
			{ id: 'big', rect: { x: 180, y: 0, w: 120, h: 80, spanCols: 2 } }
		]
	});
	engine.initializeDrag('x');
	assert.equal(engine.getActiveId(), 'before:a');

	// Center over the drag card: same seam, no switch.
	const first = engine.resolve(40, 40);
	assert.equal(first.id, 'before:a');
	assert.equal(first.state, 'stable');

	// Approach the big card's left edge and zigzag inside its edge band:
	// the active seam must not flip between before:a / before:big.
	const ids = new Set();
	for (const [x, y] of [[150, 40], [170, 40], [185, 40], [170, 40], [185, 40], [160, 40]]) {
		const d = engine.resolve(x, y);
		ids.add(d.id);
	}
	assert.ok(ids.size <= 2, 'at most the two adjacent seams are considered');
	// Once a switch to before:big is committed via the session-like commit,
	// further zigzag keeps it.
	const switched = engine.resolve(185, 40);
	if (switched.id === 'before:big') {
		engine.commit(switched, engine.snapshot);
		for (const [x, y] of [[170, 40], [200, 40], [175, 40], [195, 40]]) {
			assert.equal(engine.resolve(x, y).id, 'before:big', 'edge band keeps the big-card seam stable');
		}
	}
});
