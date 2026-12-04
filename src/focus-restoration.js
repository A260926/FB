/**
 * Optional, per-history-entry focus restoration for the History API
 * {@link LocationProvider}.
 *
 * Controls opt in with `data-iso-focus-key="stable-key"`. A leaf page marks
 * its first-entry landing point with the `data-iso-focus-default` attribute.
 *
 * Records live only for the lifetime of a single Provider mount and are keyed
 * by a token stored in `history.state`, so two visits to the same URL each
 * remember their own control.
 */

/** Attribute holding the stable key that identifies a focusable control. */
export const FOCUS_KEY_ATTRIBUTE = 'data-iso-focus-key';
/** Attribute marking the default focus target of a leaf page. */
export const FOCUS_DEFAULT_ATTRIBUTE = 'data-iso-focus-default';
/** Key used to store the per-history-entry token inside `history.state`. */
const ENTRY_TOKEN_KEY = '__preactIsoFocusEntry';

/**
 * @typedef {Object} FocusRecord
 * @property {string} url
 * @property {string | null} key
 */

/**
 * @typedef {Object} RouterFocusReport
 * @property {Node | null | undefined} root The Router's committed DOM node.
 * @property {boolean} suspended Whether the latest commit suspended.
 * @property {string} url The location path the report belongs to.
 */

/**
 * @typedef {Object} PendingFocus
 * @property {number} gen Monotonic navigation generation.
 * @property {string | null} entry Token of the target history entry.
 * @property {string | null} restoreKey Saved key to restore, if any.
 * @property {EventTarget | null} baseline Focused element when navigation armed.
 * @property {boolean} userYielded Whether the user moved focus while waiting.
 */

let tokenSequence = 0;

function createEntryToken() {
	tokenSequence += 1;
	return `iso-focus-${Date.now().toString(36)}-${tokenSequence}-${Math.random()
		.toString(36)
		.slice(2, 8)}`;
}

/** @returns {Record<string, unknown>} */
function readHistoryState() {
	const state = history.state;
	return state && typeof state === 'object' ? /** @type {Record<string, unknown>} */ (state) : {};
}

/** @returns {string | null} */
function readEntryToken() {
	const state = history.state;
	if (state && typeof state === 'object') {
		const token = /** @type {Record<string, unknown>} */ (state)[ENTRY_TOKEN_KEY];
		if (typeof token === 'string') return token;
	}
	return null;
}

/**
 * Whether an element can currently receive focus. The final say comes from
 * actually calling `focus()` and checking `activeElement`, but the cheap
 * checks here skip obviously unusable candidates.
 *
 * @param {Element} el
 * @returns {boolean}
 */
function isFocusableCandidate(el) {
	if (!el.isConnected) return false;
	if (el.hasAttribute('disabled') || /** @type {any} */ (el).disabled === true) return false;
	if (el.hasAttribute('inert') || /** @type {any} */ (el).inert === true) return false;
	if (el.closest('[inert]') != null) return false;
	if (el.hasAttribute('hidden') || el.closest('[hidden]') != null) return false;
	const style = getComputedStyle(el);
	if (style.display === 'none' || style.visibility === 'hidden' || style.visibility === 'collapse') {
		return false;
	}
	return typeof /** @type {HTMLElement} */ (el).focus === 'function';
}

/**
 * @param {ParentNode} scope
 * @param {string} key
 * @returns {Element[]}
 */
function findKeyedElements(scope, key) {
	let selector;
	try {
		selector = `[${FOCUS_KEY_ATTRIBUTE}="${CSS.escape(key)}"]`;
	} catch {
		selector = `[${FOCUS_KEY_ATTRIBUTE}]`;
	}
	return Array.from(scope.querySelectorAll(selector));
}

/**
 * Creates the focus restoration controller owned by one `LocationProvider`.
 *
 * The Router reports its commit state through {@link reportRouter}; the
 * LocationProvider's navigation reducer calls the mutation/pop hooks below.
 */
export function createFocusRestoration() {
	/** @type {Map<string, FocusRecord>} */
	const records = new Map();
	/** @type {Map<object, RouterFocusReport>} */
	const routers = new Map();

	let destroyed = false;
	let scheduled = false;
	let applyingFocus = false;
	let generation = 0;
	/** @type {string | null} */
	let currentEntry = null;
	/** @type {PendingFocus | null} */
	let pending = null;

	/**
	 * Annotate the history entry active at mount with a fresh token. The
	 * initial mount never arms a focus move; this only establishes the record
	 * the first navigation can return to.
	 */
	function mount() {
		currentEntry = readEntryToken() || createEntryToken();
		if (!records.has(currentEntry)) {
			records.set(currentEntry, { url: location.pathname + location.search, key: null });
		}
		// Merge into the existing state so business fields are preserved.
		history.replaceState(
			{ ...readHistoryState(), [ENTRY_TOKEN_KEY]: currentEntry },
			'',
			location.pathname + location.search
		);
		document.addEventListener('focusin', handleFocusIn, true);
	}

	function destroy() {
		destroyed = true;
		document.removeEventListener('focusin', handleFocusIn, true);
		records.clear();
		routers.clear();
		pending = null;
	}

	/**
	 * Remember the keyed control focused in the entry being left and build the
	 * state object (including a fresh entry token) for the incoming history
	 * mutation.
	 *
	 * @param {'push' | 'replace'} kind
	 * @param {string} url
	 * @returns {{ state: Record<string, unknown>, entry: string }}
	 */
	function prepareMutation(kind, url) {
		captureFocusedKey();
		const entry = createEntryToken();
		return {
			entry,
			state: { ...readHistoryState(), [ENTRY_TOKEN_KEY]: entry }
		};
	}

	/**
	 * Arm restoration for a push/replace navigation once the history mutation
	 * has been performed.
	 *
	 * @param {'push' | 'replace'} kind
	 * @param {string} url
	 * @param {string} entry
	 */
	function commitMutation(kind, url, entry) {
		currentEntry = entry;
		// `replace` keeps the history slot but starts a brand-new record: the
		// replaced page's focused control must not be inherited.
		records.set(entry, { url, key: null });
		arm({ restoreKey: null });
	}

	/**
	 * Arm restoration for a back/forward traversal. The browser has already
	 * restored the target entry's `history.state`, which carries its token.
	 *
	 * @param {string} url
	 */
	function commitPop(url) {
		const entry = readEntryToken();
		currentEntry = entry;
		/** @type {string | null} */
		let restoreKey = null;
		if (entry) {
			let record = records.get(entry);
			if (!record) {
				record = { url, key: null };
				records.set(entry, record);
			}
			restoreKey = record.key;
		}
		arm({ restoreKey });
	}

	/** Capture the currently focused keyed control into the current record. */
	function captureFocusedKey() {
		const active = document.activeElement;
		if (!(active instanceof Element) || currentEntry == null) return;
		const keyed = active.closest(`[${FOCUS_KEY_ATTRIBUTE}]`);
		if (!keyed) return;
		const key = keyed.getAttribute(FOCUS_KEY_ATTRIBUTE);
		if (key == null) return;
		const record =
			records.get(currentEntry) || { url: location.pathname + location.search, key: null };
		record.key = key;
		records.set(currentEntry, record);
	}

	/** @param {FocusEvent} event */
	function handleFocusIn(event) {
		const target = event.target;
		if (!(target instanceof Element) || applyingFocus) return;

		const keyed = target.closest(`[${FOCUS_KEY_ATTRIBUTE}]`);
		if (keyed) {
			const key = keyed.getAttribute(FOCUS_KEY_ATTRIBUTE);
			if (key != null && currentEntry != null) {
				const record = records.get(currentEntry);
				if (record) record.key = key;
				else records.set(currentEntry, { url: location.pathname + location.search, key });
			}
		}

		// Any user-initiated focus away from the navigation trigger baseline
		// (the clicked link / the control that called `route()`) makes the
		// pending automatic move yield. A focus event on <body>/<html> is the
		// browser's fallback when the previously focused route control was
		// unmounted, not a user choice, so it must not count as a yield.
		if (
			pending &&
			target !== pending.baseline &&
			target !== document.body &&
			target !== document.documentElement
		) {
			pending.userYielded = true;
		}
	}

	/**
	 * @param {{ restoreKey: string | null }} request
	 */
	function arm(request) {
		generation += 1;
		pending = {
			gen: generation,
			entry: currentEntry,
			restoreKey: request.restoreKey,
			baseline: document.activeElement,
			userYielded: false
		};
		// Evaluation is driven by Router commit reports, never by the arm
		// itself: the new page has not rendered yet at this point.
	}

	/**
	 * Called by every `<Router>` after its layout effect runs. A suspended
	 * report means that Router's branch is still waiting for a lazy page;
	 * when all reports are settled the whole matched branch is displayed.
	 *
	 * @param {object} id Stable identity of the Router instance.
	 * @param {RouterFocusReport} report
	 */
	function reportRouter(id, report) {
		routers.set(id, report);
		scheduleEvaluate();
	}

	/** @param {object} id */
	function unregisterRouter(id) {
		if (routers.delete(id)) scheduleEvaluate();
	}

	function scheduleEvaluate() {
		if (scheduled || destroyed) return;
		scheduled = true;
		queueMicrotask(() => {
			scheduled = false;
			evaluate();
		});
	}

	function evaluate() {
		if (destroyed || !pending) return;
		const request = pending;

		// The entire current match branch must be committed: a single nested
		// Router still suspended (parent layout visible, child loading) blocks
		// the move.
		for (const report of routers.values()) {
			if (report.suspended) return;
		}

		// Each navigation request is consumed once, so repeated renders and
		// duplicate reports can never move focus a second time.
		pending = null;

		// The user actively moved focus while the page was loading: yield.
		if (request.userYielded) return;

		const scope = resolveLeafScope();
		/** @type {Element[]} */
		const candidates = [];

		if (request.restoreKey != null) {
			candidates.push(...findKeyedElements(scope, request.restoreKey));
		}
		const defaultTarget = scope.querySelector(`[${FOCUS_DEFAULT_ATTRIBUTE}]`);
		if (defaultTarget) candidates.push(defaultTarget);

		// Restore the saved key first, then the leaf default, then give up and
		// keep the current focus. Every move uses preventScroll so focus never
		// changes the scroll position.
		for (const candidate of candidates) {
			if (!isFocusableCandidate(candidate)) continue;
			if (focusElement(candidate)) return;
		}
	}

	/**
	 * Scope lookup to the currently displayed leaf page: the innermost
	 * committed Router root (nested Router roots are contained in their parent
	 * layout root). Falls back to the document when no Router reported a DOM
	 * root.
	 *
	 * @returns {ParentNode}
	 */
	function resolveLeafScope() {
		/** @type {Element[]} */
		const roots = [];
		for (const report of routers.values()) {
			const root = report.root;
			if (root instanceof Element && root.isConnected) roots.push(root);
		}
		if (roots.length === 0) return document;

		let leaf = roots[0];
		for (const root of roots) {
			if (leaf !== root && leaf.contains(root)) leaf = root;
		}
		return leaf;
	}

	/**
	 * @param {Element} el
	 * @returns {boolean} Whether focus actually landed on `el`.
	 */
	function focusElement(el) {
		applyingFocus = true;
		try {
			/** @type {HTMLElement} */ (el).focus({ preventScroll: true });
		} catch {
			// Ignore and let the fallback chain try the next candidate.
		} finally {
			applyingFocus = false;
		}
		return document.activeElement === el;
	}

	return {
		mount,
		destroy,
		prepareMutation,
		commitMutation,
		commitPop,
		reportRouter,
		unregisterRouter
	};
}

/** @typedef {ReturnType<typeof createFocusRestoration>} FocusRestoration */
