/**
 * GridSession
 *
 * Frame-driven orchestration around {@link GridEngine}. It owns the exact
 * measure → decide → tentatively insert → re-measure → wrap-detect →
 * freeze-reference sequence used by both the DOM integration and the
 * fixed-geometry/frame-clock tests.
 *
 * The session is deliberately DOM-agnostic: geometry, insertion, restoration
 * and placeholder-marker feedback all go through an `adapter`:
 *
 *   adapter.measure()                 -> GridSnapshot (real layout rects)
 *   adapter.move(decision)            -> apply the insertion to the store/DOM
 *   adapter.getOrder()                -> stable card ids in DOM order
 *   adapter.restore(order)            -> restore the initial order (cancel)
 *   adapter.marker?.show(seam, snap)  -> placeholder feedback
 *   adapter.marker?.hide()
 *
 * A frame clock (`{ request(cb), cancel(id), now() }`) is injected so tests
 * can advance frames deterministically; the browser integration passes the
 * real requestAnimationFrame clock but normally drives `pushPoint` directly
 * from Sortable's dragover events.
 */

import GridEngine, { detectWrap } from './GridEngine.js';


function createRafClock() {
	if (typeof requestAnimationFrame !== 'undefined') {
		return {
			request(cb) {
				return requestAnimationFrame(cb);
			},
			cancel(id) {
				cancelAnimationFrame(id);
			},
			now() {
				return (typeof performance !== 'undefined' && performance.now) ? performance.now() : Date.now();
			}
		};
	}

	// Node / non-browser fallback: manual-style timers.
	return {
		request(cb) {
			return setTimeout(() => cb(Date.now()), 16);
		},
		cancel(id) {
			clearTimeout(id);
		},
		now() {
			return Date.now();
		}
	};
}


export class GridSession {
	/**
	 * @param {Object} adapter
	 * @param {Object} [options]
	 * @param {Object} [options.engine]      options forwarded to GridEngine
	 * @param {Object} [options.clock]       injectable frame clock
	 * @param {boolean} [options.loop=false] run a continuous rAF loop after start
	 * @param {Function} [options.onEvent]   `(type, payload) => void`
	 */
	constructor(adapter, options = {}) {
		this.adapter = adapter;
		this.options = options;
		this.clock = options.clock || createRafClock();
		this.engine = new GridEngine(options.engine || {});

		this._listeners = new Map();
		this._frameId = null;
		this._running = false;
		this._pointer = null;
		this._lastResult = null;

		this.dragId = adapter.dragId || null;
		this.initialOrder = null;
		this.appliedId = null;
		this.lastWrap = null;
		this.frame = 0;
	}

	on(type, fn) {
		if (!this._listeners.has(type)) this._listeners.set(type, new Set());
		this._listeners.get(type).add(fn);
		return () => this.off(type, fn);
	}

	off(type, fn) {
		this._listeners.get(type) && this._listeners.get(type).delete(fn);
	}

	emit(type, payload) {
		this._listeners.get(type) && this._listeners.get(type).forEach(fn => {
			try { fn(payload); } catch (err) { /* listener errors must not break dragging */ }
		});
		if (typeof this.options.onEvent === 'function') {
			this.options.onEvent(type, payload);
		}
	}

	/** Capture the initial DOM order and establish the starting seam. */
	start() {
		this._running = true;
		this.frame = 0;
		this.initialOrder = this.adapter.getOrder ? this.adapter.getOrder() : null;

		const snapshot = this.adapter.measure();
		this.engine.update(snapshot);
		this.engine.initializeDrag(this.dragId);
		this.appliedId = this.engine.getActiveId();

		this.emit('start', { order: this.initialOrder, activeId: this.appliedId, snapshot });

		if (this.options.loop) {
			this._schedule();
		}

		return this;
	}

	/** Store the latest drag-center point. */
	setPointer(x, y) {
		this._pointer = { x, y };
	}

	/**
	 * Event-driven entry point: store the point and run one evaluation frame.
	 * @return {Object|null} step result
	 */
	pushPoint(x, y) {
		this.setPointer(x, y);
		return this.step();
	}

	/**
	 * Advance one frame: measure, decide, and commit exactly one seam change
	 * (if the decision differs from the applied one). Safe to call manually
	 * from a test clock or from the rAF loop.
	 */
	step() {
		if (!this._running) return null;
		this.frame++;

		if (!this._pointer) {
			this.emit('frame', { frame: this.frame, changed: false });
			return { changed: false, frame: this.frame };
		}

		// 1. Real layout geometry (animation transforms already excluded by
		//    the adapter). This is the geometry used for decisions.
		const pre = this.adapter.measure();
		this.engine.update(pre);

		// 2. Decide with sticky hysteresis against frozen references.
		const decision = this.engine.resolve(this._pointer.x, this._pointer.y);

		if (!decision) {
			this._emitFrame(false);
			return { changed: false, decision: null, frame: this.frame };
		}

		// 3. Same committed seam (stable / hold): no DOM mutation, no
		//    re-measure feedback loop.
		if (decision.id === this.appliedId) {
			this._updateMarker(decision.seam || this._findSeam(decision.id), pre);
			this._lastResult = { changed: false, decision, frame: this.frame };
			this.emit('stable', { decision, frame: this.frame });
			this._emitFrame(false);
			return this._lastResult;
		}

		// 4. Tentatively apply the candidate insertion (this is the
		//    "hypothetical insertion" the spec asks us to re-measure after).
		this.emit('beforeCommit', { decision, pre, frame: this.frame });
		this.adapter.move(decision);

		// 5. Re-measure the real layout after insertion and detect wrapping.
		const post = this.adapter.measure();
		const wrap = detectWrap(pre, post, this.engine.options);
		this.lastWrap = wrap;

		// 6. Freeze the reference boundary FROM THE PRE-INSERTION snapshot so
		//    leaving this seam is judged against the geometry before the
		//    placeholder deformed the grid. Then refresh candidate seams from
		//    the post-insertion layout for the *next* decision.
		this.engine.commit(decision, pre);
		this.engine.update(post);
		this.appliedId = decision.id;

		const postSeam = this._findSeam(decision.id);
		this._updateMarker(postSeam || decision.seam, post);

		const result = { changed: true, decision, pre, post, wrap, frame: this.frame };
		this._lastResult = result;
		this.emit('commit', result);
		if (wrap.wrapped) {
			this.emit('wrap', wrap);
		}
		this._emitFrame(true);
		return result;
	}

	/** Run one scheduled animation frame (used by the injected clock). */
	tick() {
		const result = this.step();
		if (this._running && this.options.loop) {
			this._schedule();
		}
		return result;
	}

	/**
	 * Cancel the drag: restore the order captured at `start()` and hide the
	 * seam marker. The adapter is responsible for any FLIP animation.
	 */
	cancel() {
		if (!this._running && !this.initialOrder) return { cancelled: false };

		this._running = false;
		if (this._frameId != null) {
			this.clock.cancel(this._frameId);
			this._frameId = null;
		}

		let restored = null;
		if (this.initialOrder && this.adapter.restore) {
			restored = this.adapter.restore(this.initialOrder);
		}

		if (this.adapter.marker && this.adapter.marker.hide) {
			this.adapter.marker.hide();
		}

		this.engine.reset();
		this.appliedId = null;

		const payload = { order: this.initialOrder, restored, frame: this.frame };
		this.emit('cancel', payload);
		return { cancelled: true, ...payload };
	}

	destroy() {
		this.cancel();
		this._listeners.clear();
	}

	// ── internals ──────────────────────────────────────────────────────────

	_schedule() {
		this._frameId = this.clock.request(() => this.tick());
	}

	_findSeam(id) {
		return this.engine.seams.find(s => s.id === id) || null;
	}

	_updateMarker(seam, snapshot) {
		const marker = this.adapter.marker;
		if (!marker || !marker.show || !seam) return;
		marker.show(seam, snapshot || this.engine.snapshot);
	}

	_emitFrame(changed) {
		this.emit('frame', { frame: this.frame, changed });
	}
}

export default GridSession;
