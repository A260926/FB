/**
 * Optional, session-scoped navigation focus restoration for the History API
 * based `<LocationProvider>`.
 *
 * Controls opt in with `data-iso-focus-key="<id>"`. Each history entry keeps
 * its own memory of the keyed control that was focused when the entry was
 * last left, so two visits to the same URL never share a record. The memory
 * lives only for the lifetime of the `<LocationProvider>` mount; the history
 * state only carries an opaque entry id used to look the record up.
 */

export const FOCUS_KEY_ATTRIBUTE = 'data-iso-focus-key';
export const FOCUS_DEFAULT_ATTRIBUTE = 'data-iso-focus-default';

/** Key inside `history.state` holding the opaque per-entry id. */
const ENTRY_STATE_KEY = '__preactIsoFocusEntry';

let entrySequence = 0;

/**
 * @returns {string}
 */
function createEntryId() {
	entrySequence += 1;
	return `preact-iso-focus-${entrySequence}-${Math.random().toString(36).slice(2, 8)}`;
}

/**
 * @param {unknown} state
 * @returns {string | null}
 */
export function readEntryId(state) {
	if (state && typeof state === 'object') {
		const id = /** @type {Record<string, unknown>} */ (state)[ENTRY_STATE_KEY];
		if (typeof id === 'string') return id;
	}
	return null;
}

/**
 * Merge the entry id into an existing history state while preserving every
 * business field already stored there.
 * @param {unknown} state
 * @param {string} entryId
 * @returns {Record<string, unknown>}
 */
function withEntryId(state, entryId) {
	const next = state && typeof state === 'object' ? { .../** @type {Record<string, unknown>} */ (state) } : {};
	next[ENTRY_STATE_KEY] = entryId;
	return next;
}

/**
 * Escape a key for use inside a double-quoted CSS attribute selector.
 * @param {string} key
 * @returns {string}
 */
function escapeAttributeValue(key) {
	return key.replace(/\\/g, '\\\\').replace(/"/g, '\\"');
}

/**
 * Whether a control is currently present and able to receive focus.
 *
 * The restoration contract only ever lands on a usable control: elements that
 * have been removed from the document, are hidden, disabled, or live inside
 * an `inert` region are skipped in favour of the page's default landing.
 * @param {Element | null | undefined} el
 * @returns {el is HTMLElement}
 */
export function isUsableFocusTarget(el) {
	if (!el || el.nodeType !== 1 || !el.isConnected) return false;
	const target = /** @type {HTMLElement} */ (el);

	// Explicitly disabled controls (including form controls disabled through a
	// parent <fieldset disabled>, aside from the first <legend>).
	if (/** @type {any} */ (target).disabled === true || target.hasAttribute('disabled')) {
		return false;
	}
	const disabledFieldset = target.closest('fieldset[disabled]');
	if (disabledFieldset) {
		const legend = disabledFieldset.querySelector('legend');
		const insideLegend = legend && legend.contains(target);
		if (!insideLegend) return false;
	}

	// Hidden via the `hidden` attribute or computed styling.
	if (target.hidden === true) return false;
	const style = typeof getComputedStyle === 'function' ? getComputedStyle(target) : null;
	if (style && (style.display === 'none' || style.visibility === 'hidden' || style.contentVisibility === 'hidden')) {
		return false;
	}

	// Inside an inert region (the `inert` IDL property or attribute on an
	// ancestor; `closest` covers both the element itself and its ancestors).
	if (/** @type {any} */ (target).inert === true || target.closest('[inert]')) {
		return false;
	}

	return typeof target.focus === 'function';
}

/**
 * @typedef {Object} RouterBoundaryState
 * @property {boolean} pending   - the Router's current route is suspended/loading
 * @property {string | null} url - the url the boundary is currently rendering
 * @property {Element | null} root - a DOM root of the Router's committed output
 */

/**
 * @typedef {Object} FocusRequest
 * @property {number} generation
 * @property {string} url
 * @property {'push' | 'replace' | 'pop'} kind
 * @property {string} entryId
 * @property {string | null} rememberedKey
 * @property {boolean} interrupted - the user moved focus while waiting
 * @property {boolean} settled
 */

export class FocusRestorationController {
	constructor() {
		/** @type {Map<string, string>} */
		this.records = new Map();
		/** @type {Map<number, RouterBoundaryState>} */
		this.routers = new Map();
		/** @type {string | null} */
		this.entryId = null;
		this.generation = 0;
		/** @type {FocusRequest | null} */
		this.request = null;
		this.disposed = false;
		this._scheduled = false;
		this._focusing = false;
		this._handleFocusIn = this._handleFocusIn.bind(this);
	}

	/** Start listening for focus movement and stamp the initial history entry. */
	attach() {
		document.addEventListener('focusin', this._handleFocusIn);

		if (!this.entryId) {
			const existing = readEntryId(history.state);
			if (existing) {
				this.entryId = existing;
			} else {
				this.entryId = createEntryId();
				// Stamp the current entry without changing its URL or stack
				// depth, preserving any state the application already stored.
				history.replaceState(withEntryId(history.state, this.entryId), '', location.pathname + location.search);
			}
		}
	}

	/** Drop all session state and listeners when the Provider unmounts. */
	detach() {
		document.removeEventListener('focusin', this._handleFocusIn);
		this.disposed = true;
		this.request = null;
		this.records.clear();
		this.routers.clear();
	}

	/**
	 * State for a new history entry created by a push navigation. The focus
	 * currently held by the page being left is remembered under its entry.
	 * @returns {Record<string, unknown> | null}
	 */
	preparePush() {
		if (this.disposed) return null;
		this._captureActiveKey();
		const entryId = createEntryId();
		this.entryId = entryId;
		return withEntryId(history.state, entryId);
	}

	/**
	 * State for a replace navigation. Replace overwrites the current entry and
	 * must not inherit the replaced page's focus memory, so the old record is
	 * discarded and a fresh entry id is issued.
	 * @returns {Record<string, unknown> | null}
	 */
	prepareReplace() {
		if (this.disposed) return null;
		this._captureActiveKey();
		if (this.entryId) this.records.delete(this.entryId);
		const entryId = createEntryId();
		this.entryId = entryId;
		return withEntryId(history.state, entryId);
	}

	/**
	 * Called from `LocationProvider` once React has committed a new location.
	 * The first location (initial mount) never requests automatic focus.
	 * @param {string} url
	 * @param {'push' | 'replace' | 'pop'} kind
	 */
	handleLocationChange(url, kind) {
		if (this.disposed) return;

		const generation = ++this.generation;
		let entryId = this.entryId || createEntryId();
		let rememberedKey = null;

		if (kind === 'pop') {
			// Back/forward restores the state belonging to the traversed entry.
			entryId = readEntryId(history.state) || entryId;
			this.entryId = entryId;
			rememberedKey = this.records.get(entryId) || null;
		}

		this.request = {
			generation,
			url,
			kind,
			entryId,
			rememberedKey,
			interrupted: false,
			settled: false
		};
		this._scheduleEvaluate();
	}

	/**
	 * @param {number} routerId
	 */
	registerRouter(routerId) {
		if (!this.routers.has(routerId)) {
			this.routers.set(routerId, { pending: false, url: null, root: null });
		}
	}

	/**
	 * @param {number} routerId
	 */
	unregisterRouter(routerId) {
		this.routers.delete(routerId);
		this._scheduleEvaluate();
	}

	/**
	 * A Router's matched route suspended and is still loading (this covers
	 * nested Routers while their leaf page is pending).
	 * @param {number} routerId
	 * @param {string} url
	 */
	routerPending(routerId, url) {
		const state = this._routerState(routerId);
		state.pending = true;
		state.url = url;
		this._scheduleEvaluate();
	}

	/**
	 * A Router committed a non-suspended render: its part of the matched branch
	 * is now displayed.
	 * @param {number} routerId
	 * @param {string} url
	 * @param {Element | Text | null} [dom]
	 */
	routerReady(routerId, url, dom) {
		const state = this._routerState(routerId);
		state.pending = false;
		state.url = url;
		const root = normalizeRoot(dom);
		if (root) state.root = root;
		this._scheduleEvaluate();
	}

	/**
	 * @param {number} routerId
	 * @returns {RouterBoundaryState}
	 */
	_routerState(routerId) {
		let state = this.routers.get(routerId);
		if (!state) {
			state = { pending: false, url: null, root: null };
			this.routers.set(routerId, state);
		}
		return state;
	}

	/** Remember the keyed control currently focused, if any. */
	_captureActiveKey() {
		const active = document.activeElement;
		if (active && active.nodeType === 1) {
			const key = /** @type {Element} */ (active).getAttribute(FOCUS_KEY_ATTRIBUTE);
			if (key != null && this.entryId) this.records.set(this.entryId, key);
		}
	}

	/**
	 * Focus movement listener: keeps the per-entry record current and notices
	 * when the user takes focus while an automatic move is still waiting.
	 * @param {FocusEvent} event
	 */
	_handleFocusIn(event) {
		const el = event.target;
		if (!el || el.nodeType !== 1) return;
		const key = /** @type {Element} */ (el).getAttribute(FOCUS_KEY_ATTRIBUTE);
		if (key != null && this.entryId) this.records.set(this.entryId, key);

		// Focus triggered by our own restoration must not count as user input.
		if (this._focusing) return;
		const request = this.request;
		if (request && !request.settled && request.generation === this.generation && !request.interrupted) {
			request.interrupted = true;
		}
	}

	/** Coalesce readiness checks onto a microtask after the current commit. */
	_scheduleEvaluate() {
		if (this._scheduled || this.disposed) return;
		this._scheduled = true;
		Promise.resolve().then(() => {
			this._scheduled = false;
			this._evaluate();
		});
	}

	/** Decide whether the current request can now be fulfilled. */
	_evaluate() {
		if (this.disposed) return;
		const request = this.request;
		if (!request || request.settled || request.generation !== this.generation) return;

		// The user moved focus while the branch was still loading: yield and
		// never补做 the automatic move, even if the load finishes later.
		if (request.interrupted) {
			request.settled = true;
			return;
		}

		// Wait until every Router boundary rendering this URL has committed
		// without suspending. This is what makes nested parent/child routes
		// focus only once the whole matched branch (including a lazy leaf) is
		// actually displayed.
		for (const boundary of this.routers.values()) {
			if (boundary.url === request.url && boundary.pending) return;
		}

		this._apply(request);
	}

	/**
	 * Resolve and focus the landing control for a settled request.
	 * @param {FocusRequest} request
	 */
	_apply(request) {
		request.settled = true;

		/** @type {Element | null} */
		let target = null;

		if (request.rememberedKey) {
			const remembered = this._queryLeaf(`[${FOCUS_KEY_ATTRIBUTE}="${escapeAttributeValue(request.rememberedKey)}"]`);
			if (remembered && isUsableFocusTarget(remembered)) target = remembered;
		}

		if (!target) {
			// No usable remembered control (or a fresh visit): land on the
			// leaf page's declared default, if it is usable.
			const fallback = this._queryLeaf(`[${FOCUS_DEFAULT_ATTRIBUTE}]`);
			if (fallback && isUsableFocusTarget(fallback)) target = fallback;
		}

		// No available landing: leave focus exactly where it is.
		if (!target) return;

		this._focus(target);
	}

	/**
	 * Query candidates, preferring the innermost currently displayed leaf
	 * boundary so keys from persistent layout chrome or other pages are never
	 * restored. Document-wide lookup remains as a fallback when no Router
	 * root was reported.
	 * @param {string} selector
	 * @returns {Element | null}
	 */
	_queryLeaf(selector) {
		const matches = Array.from(document.querySelectorAll(selector));
		if (matches.length === 0) return null;

		for (const scope of this._leafScopes()) {
			const inside = matches.find(el => scope === el || scope.contains(el));
			if (inside) return inside;
		}
		return matches[0];
	}

	/**
	 * Reported Router output roots, innermost (deepest leaf) first.
	 * @returns {HTMLElement[]}
	 */
	_leafScopes() {
		const roots = [];
		for (const boundary of this.routers.values()) {
			const root = boundary.root;
			if (root && root.isConnected && root.nodeType === 1 && !roots.includes(root)) {
				roots.push(/** @type {HTMLElement} */ (root));
			}
		}
		return roots.sort((a, b) => (a.contains(b) ? 1 : b.contains(a) ? -1 : 0));
	}

	/**
	 * Move focus without scrolling the page.
	 * @param {HTMLElement} el
	 */
	_focus(el) {
		this._focusing = true;
		try {
			el.focus({ preventScroll: true });
		} catch {
			try {
				el.focus();
			} catch {
				/* element could not be focused; leave current focus in place */
			}
		} finally {
			this._focusing = false;
		}
	}
}

/**
 * Normalize a Router vnode DOM reference (element, text or comment node) to an
 * element scope root.
 * @param {Element | Text | null | undefined} dom
 * @returns {HTMLElement | null}
 */
function normalizeRoot(dom) {
	if (!dom) return null;
	if (dom.nodeType === 1) return /** @type {HTMLElement} */ (dom);
	if (dom.nodeType === 3 || dom.nodeType === 8) {
		return /** @type {HTMLElement | null} */ (dom.parentElement);
	}
	return null;
}
