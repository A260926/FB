/**
 * GridMode — DOM bridge for Sortable's explicit grid sorting mode.
 *
 * Responsibilities:
 *  - measure REAL layout rectangles of the visible grid cards (CSS FLIP
 *    transforms are compensated so animated rects never drive decisions);
 *  - build the GridSnapshot consumed by {@link GridSession}/{@link GridEngine};
 *  - own the per-instance session, the seam marker (placeholder feedback) and
 *    a ResizeObserver that refreshes geometry when the container or a card
 *    changes size externally (RTL/width switches, responsive breakpoints);
 *  - translate a committed seam into the actual DOM insertion through
 *    Sortable's drag-over pipeline (capture → insert → change → complete).
 *
 * The final order is always the DOM order produced by these insertions; the
 * browser's grid layout does all visual placement.
 */

import { closest, css, getRect, lastChild, matrix } from '../utils.js';
import { GridSession } from './GridSession.js';
import { normalizeRect } from './GridEngine.js';


const CARD_ID_PROP = '__sortableGridCardId__';
const MARKER_ATTR = 'data-sortable-grid-marker';
const ACTIVE_MODES = new Set();
let cardIdSeq = 0;


function getCardId(el) {
	if (el.getAttribute) {
		const dataId = el.getAttribute('data-id');
		if (dataId) return dataId;
	}
	if (!el[CARD_ID_PROP]) {
		cardIdSeq += 1;
		el[CARD_ID_PROP] = 'grid-card-' + cardIdSeq;
	}
	return el[CARD_ID_PROP];
}


/**
 * Layout rectangle excluding the element's own in-flight FLIP transform.
 * `getBoundingClientRect()` includes transforms; the grid decision must use
 * the real layout box so an animation cannot be mistaken for a crossing.
 */
function getLayoutRect(el) {
	const rect = getRect(el);
	const m = matrix(el, true);
	return normalizeRect({
		x: rect.left - (m ? m.e : 0),
		y: rect.top - (m ? m.f : 0),
		w: rect.width,
		h: rect.height
	});
}


function parseSpan(value) {
	if (!value) return null;
	const match = /span\s+(\d+)/.exec(String(value));
	return match ? parseInt(match[1], 10) : null;
}


export class GridMode {
	/**
	 * @param {Sortable} sortable
	 * @param {Object} [options] normalized grid options
	 */
	constructor(sortable, options) {
		this.sortable = sortable;
		this.el = sortable.el;
		this.options = Object.assign({
			marker: true,
			markerClass: 'sortable-grid-marker',
			refreshOnResize: true,
			hysteresis: 12,
			edgeHysteresis: 22,
			zonePadding: 18,
			topEpsilon: 8
		}, options || {});

		this.session = null;
		this.dragEl = null;
		this.api = null;
		this.markerEl = null;
		this._resizeObserver = null;
		this._resizeRaf = null;
		this._onWindowResize = this._handleExternalResize.bind(this);

		this.adapter = {
			get dragId() {
				return this._mode && this._mode.dragEl ? getCardId(this._mode.dragEl) : null;
			},
			measure: () => this.measureSnapshot(),
			getOrder: () => this.getCardOrder(),
			move: (decision) => this._moveDom(decision),
			restore: (order) => this.restoreOrder(order),
			marker: {
				show: (seam, snapshot) => this.showMarker(seam, snapshot),
				hide: () => this.hideMarker()
			}
		};
		// Keep a back-reference for the adapter's dynamic dragId getter.
		this.adapter._mode = this;

		if (this.options.marker) {
			this._createMarker();
		}

		if (this.options.refreshOnResize && typeof ResizeObserver !== 'undefined') {
			this._resizeObserver = new ResizeObserver(() => this._handleExternalResize());
			this._observeGeometryTargets();
		} else if (typeof window !== 'undefined') {
			window.addEventListener('resize', this._onWindowResize);
		}

		ACTIVE_MODES.add(this);
	}

	/** Normalized grid options live on the Sortable options object. */
	get gridOptions() {
		return this.sortable.options.grid && typeof this.sortable.options.grid === 'object'
			? this.sortable.options.grid
			: {};
	}

	// ── lifecycle ──────────────────────────────────────────────────────────

	/** Called from Sortable._dragStarted for the owning sortable. */
	onDragStarted(dragEl) {
		this._beginDrag(dragEl);
	}

	/**
	 * Lazily begin (or switch) the session for the element currently being
	 * dragged. Called on every grid drag-over so cross-list targets get their
	 * own geometry rules/session.
	 */
	ensureDrag(dragEl) {
		if (!dragEl) return;
		if (this.session && this.dragEl === dragEl && this.session._running) return;
		this._beginDrag(dragEl);
	}

	_beginDrag(dragEl) {
		this._endSession();
		this.dragEl = dragEl;
		this.api = null;

		const engineOptions = {
			topEpsilon: this.gridOptions.topEpsilon != null ? this.gridOptions.topEpsilon : this.options.topEpsilon,
			zonePadding: this.gridOptions.zonePadding != null ? this.gridOptions.zonePadding : this.options.zonePadding,
			hysteresis: this.gridOptions.hysteresis != null ? this.gridOptions.hysteresis : this.options.hysteresis,
			edgeHysteresis: this.gridOptions.edgeHysteresis != null ? this.gridOptions.edgeHysteresis : this.options.edgeHysteresis
		};

		this.session = new GridSession(this.adapter, { engine: engineOptions });
		this.session.start();
		this._observeGeometryTargets();
	}

	/** Drag finished (drop) — end the session without restoring order. */
	onDragEnd() {
		this._endSession();
		this.hideMarker();
	}

	/** Esc / programmatic cancel — restore the order captured at drag start. */
	cancelDrag() {
		if (!this.session) return false;
		const sortable = this.sortable;

		// Capture FLIP state of the current layout before restoring.
		if (typeof sortable.captureAnimationState === 'function') {
			sortable.captureAnimationState();
		}

		const result = this.session.cancel();

		if (typeof sortable.animateAll === 'function') {
			sortable.animateAll();
		}

		GridMode.notifyDragEnded();
		return result && result.cancelled;
	}

	destroy() {
		this._endSession();
		this.hideMarker();
		if (this.markerEl && this.markerEl.parentNode) {
			this.markerEl.parentNode.removeChild(this.markerEl);
		}
		if (this._resizeObserver) {
			this._resizeObserver.disconnect();
			this._resizeObserver = null;
		}
		if (typeof window !== 'undefined') {
			window.removeEventListener('resize', this._onWindowResize);
		}
		if (this._resizeRaf && typeof cancelAnimationFrame !== 'undefined') {
			cancelAnimationFrame(this._resizeRaf);
		}
		ACTIVE_MODES.delete(this);
	}

	static notifyDragEnded() {
		ACTIVE_MODES.forEach(mode => mode.onDragEnd());
	}

	// ── event entry point (called from Sortable._onDragOver) ─────────────────

	/**
	 * @param {Event} evt dragover / emulated dragover with clientX/clientY
	 * @param {Object} api Sortable closure helpers {capture, completed, changed}
	 * @return {*} the value returned by api.completed(...)
	 */
	handleDragOver(evt, api) {
		const dragEl = this.sortable.constructor.dragged;
		this.ensureDrag(dragEl);
		this.api = api || null;

		const x = evt.clientX;
		const y = evt.clientY;
		const result = this.session.pushPoint(x, y);

		if (result && result.changed) {
			return api && api.completed ? api.completed(true) : true;
		}
		return api && api.completed ? api.completed(false) : false;
	}

	// ── geometry ───────────────────────────────────────────────────────────

	/** All visible, draggable card elements in DOM order. */
	getCardElements() {
		const { options } = this.sortable;
		const ghost = this.sortable.constructor.ghost;
		const children = this.el.children;
		const cards = [];

		for (let i = 0; i < children.length; i++) {
			const child = children[i];
			if (child === this.markerEl || child === ghost) continue;
			if (child.hasAttribute && child.hasAttribute(MARKER_ATTR)) continue;
			if (css(child, 'display') === 'none') continue;
			if (!closest(child, options.draggable, this.el, false)) continue;
			cards.push(child);
		}
		return cards;
	}

	getCardOrder() {
		return this.getCardElements().map(getCardId);
	}

	measureSnapshot() {
		const direction = css(this.el, 'direction') === 'rtl' ? 'rtl' : 'ltr';
		const container = getLayoutRect(this.el);
		const dragEl = this.dragEl || this.sortable.constructor.dragged;
		const dragId = dragEl ? getCardId(dragEl) : null;

		const cards = this.getCardElements().map((el, domIndex) => {
			const style = css(el);
			const spanCols = parseSpan(el.getAttribute('data-span-cols') ||
				el.getAttribute('data-grid-span') || style.gridColumnEnd || style['grid-column-end']);
			const spanRows = parseSpan(el.getAttribute('data-span-rows') ||
				style.gridRowEnd || style['grid-row-end']);

			return {
				id: getCardId(el),
				element: el,
				domIndex,
				rect: getLayoutRect(el),
				spanCols: spanCols || 1,
				spanRows: spanRows || 1
			};
		});

		return { direction, container, cards, dragId };
	}

	/** External width/size change: re-observe targets and force a fresh step. */
	_handleExternalResize() {
		this._observeGeometryTargets();

		if (this._resizeRaf && typeof cancelAnimationFrame !== 'undefined') {
			cancelAnimationFrame(this._resizeRaf);
		}

		const run = () => {
			this._resizeRaf = null;
			if (this.session && this.session._running && this.session._pointer) {
				// Re-measure on the next frame using the new geometry; the
				// frozen active reference keeps selection stable.
				this.session.step();
			}
		};

		if (typeof requestAnimationFrame !== 'undefined') {
			this._resizeRaf = requestAnimationFrame(run);
		} else {
			run();
		}
	}

	_observeGeometryTargets() {
		if (!this._resizeObserver) return;
		this._resizeObserver.observe(this.el);
		this.getCardElements().forEach(card => this._resizeObserver.observe(card));
	}

	// ── DOM mutations ──────────────────────────────────────────────────────

	_moveDom(decision) {
		const { options } = this.sortable;
		const dragEl = this.dragEl || this.sortable.constructor.dragged;
		if (!dragEl) return;

		// Sortable's capture/change pipeline wraps the mutation exactly like
		// the built-in linear insertion branch.
		if (this.api && this.api.capture) this.api.capture();

		const el = this.el;

		if (decision.id === 'end') {
			const last = lastChild(el, options.draggable);
			if (last && last.nextSibling) {
				el.insertBefore(dragEl, last.nextSibling);
			} else {
				el.appendChild(dragEl);
			}
		} else {
			const anchorId = decision.id.indexOf('before:') === 0
				? decision.id.slice('before:'.length)
				: null;
			const anchor = anchorId ? this._elementById(anchorId) : null;

			if (anchor && anchor !== dragEl && anchor.parentNode === el) {
				el.insertBefore(dragEl, anchor);
			} else {
				// Anchor missing (e.g. cross-container timing): append safely.
				el.appendChild(dragEl);
			}
		}

		if (this.api && this.api.changed) this.api.changed();
	}

	restoreOrder(order) {
		const elements = [];
		(order || []).forEach(id => {
			const el = this._elementById(id);
			if (el) elements.push(el);
		});

		// Re-append in the recorded order; existing nodes are moved, not cloned.
		elements.forEach(el => this.el.appendChild(el));
		return elements.length;
	}

	_elementById(id) {
		const cards = this.getCardElements();
		for (let i = 0; i < cards.length; i++) {
			if (getCardId(cards[i]) === id) return cards[i];
		}
		// WeakMap-id cards without data-id can be found via the id property.
		const all = this.el.querySelectorAll ? this.el.querySelectorAll('*') : [];
		for (let i = 0; i < all.length; i++) {
			if (all[i][CARD_ID_PROP] === id) return all[i];
		}
		return null;
	}

	// ── seam marker (placeholder feedback) ──────────────────────────────────

	_createMarker() {
		const marker = document.createElement('div');
		marker.setAttribute(MARKER_ATTR, '');
		marker.className = this.options.markerClass || 'sortable-grid-marker';
		marker.setAttribute('aria-hidden', 'true');
		marker.style.position = 'fixed';
		marker.style.pointerEvents = 'none';
		marker.style.zIndex = '9999';
		marker.style.display = 'none';
		// Body-level fixed overlay: it must never become a grid child (and
		// therefore never participate in layout or draggable indexing).
		(document.body || this.el.ownerDocument.body).appendChild(marker);
		this.markerEl = marker;
	}

	showMarker(seam) {
		if (!this.markerEl || !seam || !seam.boundary) return;
		const b = seam.boundary;
		const bar = 5;
		const pad = 8;
		let style;

		if (b.axis === 'v') {
			const top = Math.min(b.from, b.to) - pad;
			const height = Math.abs(b.to - b.from) + pad * 2;
			style = {
				display: 'block',
				left: (b.at - bar / 2) + 'px',
				top: top + 'px',
				width: bar + 'px',
				height: Math.max(12, height) + 'px'
			};
			this.markerEl.classList.add('is-vertical');
			this.markerEl.classList.remove('is-horizontal');
		} else {
			const left = Math.min(b.from, b.to) - pad;
			const width = Math.abs(b.to - b.from) + pad * 2;
			style = {
				display: 'block',
				left: left + 'px',
				top: (b.at - bar / 2) + 'px',
				width: Math.max(12, width) + 'px',
				height: bar + 'px'
			};
			this.markerEl.classList.add('is-horizontal');
			this.markerEl.classList.remove('is-vertical');
		}

		this.markerEl.classList.toggle('is-edge', !!seam.edge);
		Object.assign(this.markerEl.style, style);
	}

	hideMarker() {
		if (this.markerEl) this.markerEl.style.display = 'none';
	}

	_endSession() {
		if (this.session) {
			this.session.destroy();
			this.session = null;
		}
		this.dragEl = null;
		this.api = null;
	}
}


/**
 * Create (or return the existing) GridMode for a Sortable instance.
 * @param {Sortable} sortable
 * @return {GridMode}
 */
export function createGridMode(sortable) {
	return new GridMode(sortable, sortable.options.grid && typeof sortable.options.grid === 'object'
		? sortable.options.grid
		: {});
}

export default GridMode;
