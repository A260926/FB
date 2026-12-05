/**
 * task_support/feature.test.cjs
 *
 * Centralized regression for Sortable's explicit virtual adapter mode.
 *
 * Run:   node task_support/feature.test.cjs
 *
 * The suite ships a small deterministic DOM/layout harness (no jsdom and no
 * virtual-list framework) that models:
 *   - real bubbling events + listener registration/removal accounting,
 *   - fixed-size scroll viewports with variable item heights,
 *   - a node-pool virtual renderer that RECYCLES <li> nodes onto new keys,
 *   - controllable window-render Promises (resolution order is ours),
 *   - scroll frames (scrollTop mutation + 'scroll' dispatch),
 *   - a mock DataTransfer for the native drag path.
 *
 * It drives the REAL component source artifact at ../Sortable.js (the same
 * UMD bundle task_support/baseline.cjs loads), exercising both the fallback
 * pointer path and the native HTML DnD path.
 *
 * Contract under test (see task_support/VIRTUAL_ADAPTER.md):
 *   virtual: {
 *     listId, getKeys(), getStartIndex(), getNode(key), getKey(node),
 *     getOffset(keyOrIndex), renderRange(start,end) -> Promise,
 *     move(key, targetListId, beforeKey)
 *   }
 */
'use strict';

const assert = require('node:assert/strict');
const path = require('node:path');

/* -------------------------------------------------------------------------
 * Minimal DOM / layout harness
 * ---------------------------------------------------------------------- */

const CAMEL = (s) => s.replace(/-([a-z])/g, (_, c) => c.toUpperCase());
const KEBAB = (s) => s.replace(/[A-Z]/g, (c) => '-' + c.toLowerCase());

function makeStyle() {
	const style = {};
	Object.defineProperty(style, 'cssText', {
		configurable: true,
		enumerable: true,
		get() {
			return Object.keys(style)
				.filter((k) => k !== 'cssText')
				.map((k) => KEBAB(k) + ':' + style[k])
				.join(';');
		},
		set(text) {
			for (const k of Object.keys(style)) {
				if (k !== 'cssText') delete style[k];
			}
			String(text || '').split(';').forEach((pair) => {
				const idx = pair.indexOf(':');
				if (idx < 0) return;
				const prop = pair.slice(0, idx).trim();
				const val = pair.slice(idx + 1).trim();
				if (prop) style[CAMEL(prop)] = val;
			});
		}
	});
	return style;
}

function makeClassList(node) {
	const set = new Set(String(node.className || '').split(/\s+/).filter(Boolean));
	const sync = () => { node._className = Array.from(set).join(' '); };
	return {
		add(...names) { names.forEach((n) => n && set.add(n)); sync(); },
		remove(...names) { names.forEach((n) => set.delete(n)); sync(); },
		toggle(name, force) {
			const has = set.has(name);
			const on = force === undefined ? !has : !!force;
			if (on) set.add(name); else set.delete(name);
			sync();
			return on;
		},
		contains(name) { return set.has(name); },
		toString() { return Array.from(set).join(' '); }
	};
}

class EventTargetLite {
	constructor() { this._ls = new Map(); }

	_addRecord(type, fn, opts) {
		if (!this._ls.has(type)) this._ls.set(type, new Set());
		const capture = !!(opts && (opts === true || opts.capture));
		const records = this._ls.get(type);
		for (const r of records) {
			if (r.fn === fn && r.capture === capture) return r;
		}
		const rec = { fn, capture };
		records.add(rec);
		return rec;
	}

	addEventListener(type, fn, opts) { this._addRecord(type, fn, opts); }

	removeEventListener(type, fn, opts) {
		const records = this._ls.get(type);
		if (!records) return;
		const capture = !!(opts && (opts === true || opts.capture));
		for (const r of records) {
			if (r.fn === fn && r.capture === capture) { records.delete(r); break; }
		}
		if (records.size === 0) this._ls.delete(type);
	}

	listenerCount(type) {
		const records = this._ls.get(type);
		return records ? records.size : 0;
	}

	listenerSnapshot() {
		const out = {};
		for (const [type, records] of this._ls) {
			if (records.size > 0) out[type] = records.size;
		}
		return out;
	}

	dispatchEvent(evt) {
		evt = evt || {};
		if (evt.target == null) {
			// Node's native Event exposes a read-only target getter; our own
			// event objects are plain. Define an own shadow property either way.
			try { evt.target = this; }
			catch (e) { Object.defineProperty(evt, 'target', { value: this, configurable: true, writable: true }); }
		}
		const path = [];
		let n = this;
		while (n) { path.push(n); n = n.parentNode; }

		const invoke = (node, capturePhase) => {
			const records = node._ls && node._ls.get(evt.type);
			if (!records) return;
			const snapshot = Array.from(records);
			for (const rec of snapshot) {
				if (rec.capture !== capturePhase) continue;
				if (evt._immediateStopped) break;
				try {
					if (typeof rec.fn === 'function') rec.fn.call(node, evt);
					else if (rec.fn && typeof rec.fn.handleEvent === 'function') rec.fn.handleEvent(evt);
				} catch (err) {
					// Surface listener errors immediately instead of silently dropping them.
					err.__fromHarness = true;
					throw err;
				}
				if (evt._immediateStopped) break;
				if (evt._stopped) break;
			}
		};

		// Capture phase (top -> target)
		for (let i = path.length - 1; i >= 0; i--) invoke(path[i], true);
		// Bubble phase (target -> top)
		for (const node of path) {
			evt.currentTarget = node;
			invoke(node, false);
			if (evt._stopped) break;
		}
		return !evt.defaultPrevented;
	}
}

class DomNode extends EventTargetLite {
	constructor(doc, nodeName) {
		super();
		this.ownerDocument = doc;
		this.nodeType = 1;
		this.nodeName = String(nodeName || 'div').toUpperCase();
		this.tagName = this.nodeName;
		this.parentNode = null;
		this.childNodes = [];
		this.children = [];
		this.attributes = {};
		this.dataset = {};
		this.style = makeStyle();
		this._className = '';
		this.classList = makeClassList(this);
		this.draggable = false;
		this._text = null;
		this._isGhost = false;
		this._view = null;       // list viewport geometry
		this._itemLayout = null; // { top, height } logical content geometry
		this.clientWidth = 0;
		this.clientHeight = 0;
		this._scrollTop = 0;
		this._scrollLeft = 0;
		this._scrollHeight = 0;

		Object.defineProperty(this, 'className', {
			get() { return this._className; },
			set(v) {
				this._className = String(v || '');
				const set = new Set(this._className.split(/\s+/).filter(Boolean));
				this.classList = makeClassList(this);
				// Re-seed the class list internal set by rebuilding through add.
				set.forEach((c) => this.classList.add(c));
			}
		});

		Object.defineProperty(this, 'scrollTop', {
			get() { return this._scrollTop; },
			set(v) {
				const max = Math.max(0, (this._scrollHeight || 0) - (this.clientHeight || 0));
				const next = Math.max(0, Math.min(Number(v) || 0, max));
				if (next === this._scrollTop) return;
				this._scrollTop = next;
				if (this.ownerDocument && this._emitScroll !== false) {
					this.dispatchEvent(this.ownerDocument.createEvent('scroll', { bubbles: false }));
				}
			}
		});
		Object.defineProperty(this, 'scrollLeft', {
			get() { return this._scrollLeft; },
			set(v) { this._scrollLeft = Math.max(0, Number(v) || 0); }
		});
	}

	get scrollHeight() { return this._scrollHeight || this.clientHeight || 0; }
	get textContent() {
		if (this._text != null) return this._text;
		return this.childNodes.map((c) => c.textContent).join('');
	}
	set textContent(v) {
		this._text = v == null ? null : String(v);
		this.childNodes.length = 0;
		this.children.length = 0;
		if (this._text === '') this._text = null;
	}

	setAttribute(name, value) {
		this.attributes[name] = String(value);
		if (name === 'class') this.className = value;
		if (name.startsWith('data-')) {
			const key = CAMEL(name.slice(5));
			this.dataset[key] = String(value);
		}
	}
	getAttribute(name) { return Object.prototype.hasOwnProperty.call(this.attributes, name) ? this.attributes[name] : null; }
	removeAttribute(name) { delete this.attributes[name]; }

	appendChild(child) {
		if (child.parentNode) child.parentNode.removeChild(child);
		child.parentNode = this;
		this.childNodes.push(child);
		if (child.nodeType === 1) this.children.push(child);
		return child;
	}
	insertBefore(child, ref) {
		if (child.parentNode) child.parentNode.removeChild(child);
		child.parentNode = this;
		const idx = ref ? this.childNodes.indexOf(ref) : -1;
		if (idx < 0) return this.appendChild(child);
		this.childNodes.splice(idx, 0, child);
		const cidx = ref.nodeType === 1 ? this.children.indexOf(ref) : -1;
		if (child.nodeType === 1) {
			if (cidx < 0) this.children.push(child);
			else this.children.splice(cidx, 0, child);
		}
		return child;
	}
	removeChild(child) {
		const i = this.childNodes.indexOf(child);
		if (i >= 0) this.childNodes.splice(i, 1);
		const ci = this.children.indexOf(child);
		if (ci >= 0) this.children.splice(ci, 1);
		if (child.parentNode === this) child.parentNode = null;
		return child;
	}
	get firstChild() { return this.childNodes[0] || null; }
	get lastChild() { return this.childNodes[this.childNodes.length - 1] || null; }
	get firstElementChild() { return this.children[0] || null; }
	get lastElementChild() { return this.children[this.children.length - 1] || null; }
	get nextSibling() {
		if (!this.parentNode) return null;
		const all = this.parentNode.childNodes;
		return all[all.indexOf(this) + 1] || null;
	}
	get nextElementSibling() {
		if (!this.parentNode) return null;
		const all = this.parentNode.children;
		return all[all.indexOf(this) + 1] || null;
	}
	get previousElementSibling() {
		if (!this.parentNode) return null;
		const all = this.parentNode.children;
		return all[all.indexOf(this) - 1] || null;
	}

	contains(other) {
		let n = other;
		while (n) { if (n === this) return true; n = n.parentNode; }
		return false;
	}

	matches(selector) {
		if (!selector) return false;
		let sel = String(selector).trim();
		if (sel[0] === '>') sel = sel.slice(1);
		// Very small selector engine: tag, .class, [attr], combined, comma list.
		return sel.split(',').some((part) => {
			part = part.trim();
			if (!part) return false;
			const tokens = part.match(/([.#]?[A-Za-z0-9_-]+|\[[^\]]+\])/g) || [];
			return tokens.every((tok) => {
				if (tok[0] === '.') return this.classList.contains(tok.slice(1));
				if (tok[0] === '#') return this.attributes.id === tok.slice(1);
				if (tok[0] === '[') {
					const m = tok.slice(1, -1).split('=');
					return this.getAttribute(m[0]) != null && (m.length < 2 || this.getAttribute(m[0]) === m[1].replace(/^["']|["']$/g, ''));
				}
				return this.nodeName === tok.toUpperCase();
			});
		});
	}

	getElementsByTagName(tag) {
		const out = [];
		const walk = (node) => {
			for (const c of node.children) {
				if (tag === '*' || c.nodeName === String(tag).toUpperCase()) out.push(c);
				walk(c);
			}
		};
		walk(this);
		return out;
	}
	querySelectorAll(/* selector */) { return []; }

	cloneNode(deep) {
		const copy = new DomNode(this.ownerDocument, this.nodeName);
		copy.attributes = Object.assign({}, this.attributes);
		copy._className = this._className;
		copy.classList = makeClassList(copy);
		this.classList.toString().split(/\s+/).filter(Boolean).forEach((c) => copy.classList.add(c));
		Object.assign(copy.style, this.style);
		copy.dataset = Object.assign({}, this.dataset);
		copy._text = this._text;
		copy.draggable = this.draggable;
		if (deep) for (const c of this.children) copy.appendChild(c.cloneNode(true));
		return copy;
	}

	getBoundingClientRect() {
		if (this._view) {
			const v = this._view;
			return { top: v.top, left: v.left, right: v.left + v.width, bottom: v.top + v.height, width: v.width, height: v.height };
		}
		if (this._itemLayout && this.parentNode && this.parentNode._view) {
			const v = this.parentNode._view;
			return {
				top: v.top + this._itemLayout.top - this.parentNode._scrollTop,
				left: v.left,
				right: v.left + v.width,
				bottom: v.top + this._itemLayout.top + this._itemLayout.height - this.parentNode._scrollTop,
				width: v.width,
				height: this._itemLayout.height
			};
		}
		if (this.parentNode && this.parentNode._itemLayout) return this.parentNode.getBoundingClientRect();
		return { top: 0, left: 0, right: 0, bottom: 0, width: 0, height: 0 };
	}
}

class FakeCustomEvent {
	constructor(type, init) {
		init = init || {};
		this.type = type;
		this.bubbles = !!init.bubbles;
		this.cancelable = !!init.cancelable;
		this.detail = init.detail || null;
	}
}

class Harness {
	constructor() {
		this.lists = [];
		this.errors = [];

		this.window = {
			innerWidth: 1024,
			innerHeight: 768,
			devicePixelRatio: 1,
			navigator: { userAgent: 'NodeTest/SortableFeature' },
			PointerEvent: function PointerEvent() {},
			CustomEvent: FakeCustomEvent,
			getSelection: () => ({ removeAllRanges() {}, empty() {} }),
			getComputedStyle: (el) => this.computedStyle(el),
			addEventListener() {},
			removeEventListener() {}
		};

		this.doc = new EventTargetLite();
		this.doc.nodeType = 9;
		this.doc.defaultView = this.window;
		this.doc.scrollingElement = null;
		this.doc.documentElement = new DomNode(this.doc, 'html');
		this.doc.body = new DomNode(this.doc, 'body');
		this.doc.body.parentNode = this.doc;
		this.doc.createElement = (tag) => new DomNode(this.doc, tag);
		this.doc.createEvent = (type, init) => this.createEvent(type, init);
		this.doc.elementFromPoint = (x, y) => this.elementFromPoint(x, y);
		this.window.document = this.doc;
	}

	computedStyle(el) {
		return Object.assign({
			display: 'block',
			position: 'static',
			overflowX: 'visible',
			overflowY: 'visible',
			transform: 'none',
			width: '',
			height: ''
		}, el ? el.style : {});
	}

	createEvent(type, init) {
		const evt = Object.assign({
			type,
			bubbles: false,
			cancelable: false,
			target: null,
			currentTarget: null,
			clientX: 0,
			clientY: 0,
			button: 0,
			pointerType: 'mouse',
			key: '',
			keyCode: 0,
			defaultPrevented: false,
			preventDefault() { this.defaultPrevented = true; },
			stopPropagation() { this._stopped = true; },
			stopImmediatePropagation() { this._immediateStopped = true; this._stopped = true; },
			initEvent(t, b, c) { this.type = t; this.bubbles = !!b; this.cancelable = !!c; }
		}, init || {});
		return evt;
	}

	dispatch(node, type, init) {
		const evt = this.createEvent(type, init);
		node.dispatchEvent(evt);
		return evt;
	}

	registerList(el) { this.lists.push(el); }

	elementFromPoint(x, y) {
		let best = null;
		for (const el of this.lists) {
			const r = el.getBoundingClientRect();
			if (x < r.left || x > r.right || y < r.top || y > r.bottom) continue;
			// Prefer a rendered item whose visual rect contains the point.
			let hitItem = null;
			for (const child of el.children) {
				if (child._isGhost || child.style.pointerEvents === 'none') continue;
				const cr = child.getBoundingClientRect();
				if (x >= cr.left && x <= cr.right && y >= cr.top && y <= cr.bottom) { hitItem = child; }
			}
			if (hitItem) return hitItem;
			best = el;
		}
		return best || this.doc.documentElement;
	}
}

const harnesses = [];

function installGlobals(h) {
	global.window = h.window;
	global.document = h.doc;
	// The component references the free `CustomEvent` global while deciding
	// how to construct events; point it at the harness event class so the
	// dispatched events carry writable, test-observable fields.
	global.CustomEvent = FakeCustomEvent;
	if (harnesses.indexOf(h) < 0) harnesses.push(h);
}

const tick = (ms = 2) => new Promise((resolve) => setTimeout(resolve, ms));
const flushMicro = () => new Promise((resolve) => Promise.resolve().then(resolve));

async function waitFor(predicate, { timeout = 600, interval = 15 } = {}) {
	const start = Date.now();
	while (Date.now() - start < timeout) {
		const v = predicate();
		if (v) return v;
		await tick(interval);
	}
	throw new Error('waitFor timed out');
}

/* -------------------------------------------------------------------------
 * Controllable virtual world: two (or one) columns, variable heights,
 * node-pool recycling and deferred window renders.
 * ---------------------------------------------------------------------- */

const HEIGHT_PATTERN = [48, 64, 40, 56];
const heightFor = (i) => HEIGHT_PATTERN[i % HEIGHT_PATTERN.length];

class VirtualList {
	constructor(world, id, el, count, view) {
		this.world = world;
		this.id = id;
		this.el = el;
		this.count = count;
		this.keys = Array.from({ length: count }, (_, i) => `${id}-k${i}`);
		this.heights = this.keys.map((_, i) => heightFor(i));
		this.offsets = [0];
		for (const h of this.heights) this.offsets.push(this.offsets[this.offsets.length - 1] + h);
		this.keyIndex = new Map(this.keys.map((k, i) => [k, i]));
		this.total = this.offsets[count];

		this.windowStart = 0;
		this.windowEnd = 0;
		this.pool = [];
		this.binding = new Map();   // node -> key
		this.nodeByKey = new Map(); // key -> node

		el._view = view;
		el.clientWidth = view.width;
		el.clientHeight = view.height;
		el._scrollHeight = this.total;
		el.style.overflowY = 'auto';
		el.style.overflowX = 'hidden';
		el.style.position = 'relative';
		el.style.margin = '0';
		el.style.padding = '0';

		world.harness.registerList(el);
	}

	offsetOf(keyOrIndex) {
		if (typeof keyOrIndex === 'number') {
			const i = Math.max(0, Math.min(keyOrIndex, this.keys.length));
			return this.offsets[i];
		}
		const i = this.keyIndex.get(keyOrIndex);
		return i == null ? 0 : this.offsets[i];
	}

	ensurePool(n) {
		while (this.pool.length < n) {
			const li = this.world.harness.doc.createElement('li');
			const span = this.world.harness.doc.createElement('span');
			span.className = 'v-label';
			li.appendChild(span);
			this.pool.push(li);
		}
	}

	bind(node, key, globalIndex) {
		const h = this.heights[globalIndex];
		node.setAttribute('data-key', key);
		node.setAttribute('data-id', key);
		node.className = 'v-item'; // a real renderer resets classes on rebind
		node.style.height = h + 'px';
		node.style.margin = '0';
		const label = node.children[0];
		if (label) label.textContent = key;
		node._itemLayout = { top: this.offsets[globalIndex], height: h };
		node.clientHeight = h;
	}

	// Apply a window to the DOM using the fixed node pool (recycling).
	applyRange(start, end) {
		start = Math.max(0, start);
		end = Math.min(this.keys.length, end);
		const needed = end - start;
		this.ensurePool(Math.max(needed, 1));

		while (this.el.firstChild) this.el.removeChild(this.el.firstChild);
		this.binding = new Map();
		this.nodeByKey = new Map();
		this.windowStart = start;
		this.windowEnd = end;

		for (let k = 0; k < needed; k++) {
			const globalIndex = start + k;
			const key = this.keys[globalIndex];
			const node = this.pool[k];
			this.bind(node, key, globalIndex);
			this.el.appendChild(node);
			this.binding.set(node, key);
			this.nodeByKey.set(key, node);
		}
		this.el._scrollHeight = this.offsets[this.keys.length];
	}

	scrollTo(top) {
		this.el.scrollTop = top;
	}
}

class VirtualWorld {
	constructor(harness) {
		this.harness = harness;
		this.lists = new Map();
		this.moveCalls = [];
		this.renderCalls = [];
		this.deferred = [];
		this.seq = 0;
		this.eventLog = [];
		this.owner = new Map();
	}

	addList(id, el, count, view) {
		const list = new VirtualList(this, id, el, count, view);
		this.lists.set(id, list);
		list.keys.forEach((k) => this.owner.set(k, id));
		list.applyRange(0, Math.min(6, count));
		return list;
	}

	// The application's async render request: the test controls resolution.
	renderRange(listId, start, end) {
		const rec = { seq: ++this.seq, listId, start, end, resolved: false, promise: null };
		rec.promise = new Promise((resolve) => {
			rec.resolve = () => {
				if (rec.resolved) return;
				rec.resolved = true;
				this.lists.get(listId).applyRange(start, end);
				resolve(rec);
			};
			rec.reject = (err) => { rec.resolved = true; reject(err); };
		});
		this.renderCalls.push(rec);
		this.deferred.push(rec);
		return rec.promise;
	}

	resolveAllRenders() {
		const pending = this.deferred.filter((r) => !r.resolved);
		pending.forEach((r) => r.resolve());
		return tick(3).then(flushMicro);
	}

	// The one real data mutation entry point required by the contract.
	move(key, targetListId, beforeKey) {
		this.moveCalls.push({ key, targetList: targetListId, beforeKey: beforeKey == null ? null : beforeKey });
		const sourceId = this.owner.get(key);
		const source = this.lists.get(sourceId);
		const target = this.lists.get(targetListId);
		if (!source || !target) throw new Error(`move: unknown list ${targetListId}`);

		const si = source.keys.indexOf(key);
		if (si >= 0) source.keys.splice(si, 1);
		source.keyIndex = new Map(source.keys.map((k, i) => [k, i]));
		source.heights = source.keys.map((k) => heightFor(source.keyIndex.get(k)));
		source.offsets = [0];
		for (const h of source.heights) source.offsets.push(source.offsets[source.offsets.length - 1] + h);
		source.total = source.offsets[source.keys.length];
		this.owner.delete(key);

		let bi = beforeKey == null ? target.keys.length : target.keys.indexOf(beforeKey);
		if (bi < 0) bi = target.keys.length;
		target.keys.splice(bi, 0, key);
		target.keyIndex = new Map(target.keys.map((k, i) => [k, i]));
		target.heights = target.keys.map((k) => heightFor(target.keyIndex.get(k)));
		target.offsets = [0];
		for (const h of target.heights) target.offsets.push(target.offsets[target.offsets.length - 1] + h);
		target.total = target.offsets[target.keys.length];
		this.owner.set(key, targetListId);
	}

	deleteKey(listId, key) {
		const list = this.lists.get(listId);
		const i = list.keys.indexOf(key);
		if (i < 0) return;
		list.keys.splice(i, 1);
		list.keyIndex = new Map(list.keys.map((k, idx) => [k, idx]));
		list.heights = list.keys.map((k) => heightFor(list.keyIndex.get(k)));
		list.offsets = [0];
		for (const h of list.heights) list.offsets.push(list.offsets[list.offsets.length - 1] + h);
		list.total = list.offsets[list.keys.length];
		this.owner.delete(key);
		list.applyRange(list.windowStart, list.windowEnd);
	}

	adapterFor(listId, extra) {
		const world = this;
		const list = this.lists.get(listId);
		return Object.assign({
			listId,
			getKeys: () => list.keys,
			getStartIndex: () => list.windowStart,
			getNode: (key) => list.nodeByKey.get(key) || null,
			getKey: (node) => list.binding.get(node) || null,
			getOffset: (k) => list.offsetOf(k),
			renderRange: (s, e) => world.renderRange(listId, s, e),
			move: (key, target, before) => world.move(key, target, before)
		}, extra || {});
	}

	sequence(listId) { return this.lists.get(listId).keys.slice(); }
}

/* -------------------------------------------------------------------------
 * Event recording + drag drivers
 * ---------------------------------------------------------------------- */

const EVENT_NAMES = ['choose', 'start', 'change', 'update', 'sort', 'add', 'remove', 'end', 'unchoose', 'move'];

function attachEventLog(world, sortables, tag) {
	for (const [listId, s] of sortables) {
		const el = s.el;
		for (const name of EVENT_NAMES) {
			el.addEventListener(name, (evt) => {
				world.eventLog.push({
					tag, listId, type: name,
					oldIndex: evt.oldIndex, newIndex: evt.newIndex,
					oldKey: evt.oldKey, key: evt.key, newKey: evt.newKey,
					virtualCanceled: !!evt.virtualCanceled,
					virtualCommitted: !!evt.virtualCommitted,
					virtualDeleted: !!evt.virtualDeleted
				});
			});
		}
	}
}

function itemCenter(world, listId, key) {
	const list = world.lists.get(listId);
	const node = list.nodeByKey.get(key) || list.pool[list.keyIndex.get(key) % list.pool.length];
	const r = node.getBoundingClientRect();
	return { x: Math.round(r.left + r.width / 2), y: Math.round(r.top + r.height / 2), node, rect: r };
}

async function startFallbackDrag(h, world, listId, key, { dx = 3, dy = 3 } = {}) {
	const list = world.lists.get(listId);
	const center = itemCenter(world, listId, key);
	h.dispatch(center.node, 'pointerdown', { clientX: center.x, clientY: center.y, button: 0, pointerType: 'mouse', cancelable: true });
	// First move past the touchStartThreshold arms the fallback drag.
	h.dispatch(h.doc, 'pointermove', { clientX: center.x + dx, clientY: center.y + dy, pointerType: 'mouse', cancelable: true });
	await tick(8); // flush the _dragStartId nextTick -> _dragStarted -> ghost
	const s = Sortable.get(list.el);
	assert.ok(s, 'Sortable instance registered on list');
	return { s, list, node: center.node, x: center.x, y: center.y, startX: center.x + dx, startY: center.y + dy };
}

function pointerMove(h, x, y) {
	h.dispatch(h.doc, 'pointermove', { clientX: x, clientY: y, pointerType: 'mouse' });
}

// Drive the same elementFromPoint -> _onDragOver walk the 50ms fallback
// interval performs, but deterministically and immediately.
async function pumpOver(sourceSortable) {
	sourceSortable._emulateDragOver();
	await flushMicro();
	await tick(0);
}

async function commitFallback(h, s, x, y) {
	h.dispatch(h.doc, 'pointerup', { clientX: x, clientY: y, button: 0, pointerType: 'mouse' });
	await s._virtualCommitPromise;
	await tick(3);
}

async function cancelFallback(h, s, reason) {
	if (reason === 'escape') {
		h.dispatch(h.doc, 'keydown', { key: 'Escape', keyCode: 27 });
	} else {
		h.dispatch(h.doc, 'pointercancel', { clientX: 0, clientY: 0, pointerType: 'mouse' });
	}
	await s._virtualCommitPromise;
	await tick(3);
}

function makeDataTransfer() {
	const data = {};
	return {
		effectAllowed: '', dropEffect: '',
		setData(k, v) { data[k] = String(v); },
		getData(k) { return data[k] || ''; },
		_data: data
	};
}

async function startNativeDrag(h, world, listId, key) {
	const list = world.lists.get(listId);
	const center = itemCenter(world, listId, key);
	const s = Sortable.get(list.el);
	h.dispatch(center.node, 'pointerdown', { clientX: center.x, clientY: center.y, button: 0, pointerType: 'mouse', cancelable: true });
	const dt = makeDataTransfer();
	h.dispatch(list.el, 'dragstart', { type: 'dragstart', target: center.node, dataTransfer: dt, cancelable: true });
	await tick(8); // _dragStarted
	return { s, list, node: center.node, x: center.x, y: center.y, dt };
}

function dispatchOver(h, el, x, y, dt) {
	h.dispatch(el, 'dragover', { type: 'dragover', clientX: x, clientY: y, dataTransfer: dt, cancelable: true });
}

async function commitNative(h, s, el, x, y, dt, dragNode) {
	h.dispatch(h.doc, 'drop', { type: 'drop', clientX: x, clientY: y, dataTransfer: dt, cancelable: true });
	await s._virtualCommitPromise;
	await tick(3);
	// Browser fires dragend on the source node after a native drop.
	h.dispatch(dragNode, 'dragend', { type: 'dragend', target: dragNode, dataTransfer: dt });
	await tick(3);
}

function makeListEl(h, id, view) {
	const el = h.doc.createElement('ul');
	el.id = id;
	el.setAttribute('data-test-list', id);
	h.doc.body.appendChild(el);
	el._view = view;
	return el;
}

function destroyAll(sortables) {
	for (const s of sortables) {
		try { s.destroy(); } catch (e) { /* report via caller */ throw e; }
	}
}

function expectedMoveSequence(initial, moveCall) {
	const seq = initial.slice();
	const { key, targetList, beforeKey } = moveCall;
	// Single-world helper used by single-list tests: remove then insert.
	const i = seq.indexOf(key);
	if (i >= 0) seq.splice(i, 1);
	const j = beforeKey == null ? seq.length : seq.indexOf(beforeKey);
	seq.splice(j < 0 ? seq.length : j, 0, key);
	return seq;
}

/* -------------------------------------------------------------------------
 * Test runner
 * ---------------------------------------------------------------------- */

const tests = [];
function test(name, fn) { tests.push({ name, fn }); }

let Sortable;

/* =========================================================================
 * Scenario 1: fallback pointer reorder + original node recycling mid-drag
 * ======================================================================= */
test('fallback: stable key identity survives node recycling; commit moves once', async () => {
	const h = new Harness();
	installGlobals(h);
	const world = new VirtualWorld(h);
	const el = makeListEl(h, 'recycle', { top: 100, left: 0, width: 300, height: 200 });
	world.addList('L', el, 20, { top: 100, left: 0, width: 300, height: 200 });

	const s = new Sortable(el, {
		direction: 'vertical',
		forceFallback: true,
		scroll: false,
		animation: 0,
		virtual: world.adapterFor('L')
	});
	attachEventLog(world, [['L', s]], 'recycle');

	const drag = await startFallbackDrag(h, world, 'L', 'L-k2');
	const session = Sortable.getVirtualSession();
	assert.ok(session, 'virtual session active after drag start');
	assert.equal(session.key, 'L-k2');
	assert.equal(session.originIndex, 2, 'global oldIndex is logical, not window-local');

	// The fallback preview is a clone of the original entry and keeps its key.
	const ghost = Sortable.ghost;
	assert.ok(ghost && ghost.parentNode === el, 'fallback ghost appended to list');
	assert.equal(ghost.getAttribute('data-key'), 'L-k2', 'ghost still represents original key');
	assert.ok(ghost.textContent.indexOf('L-k2') >= 0, 'ghost label is the original entry');

	// Move within the window first (boundary before L-k3).
	pointerMove(h, drag.x + 40, drag.y + 2);
	await pumpOver(s);
	assert.equal(Sortable.getVirtualSession().target.beforeKey, 'L-k3');

	// Scroll a frame: the window moves and the node pool recycles.
	world.lists.get('L').scrollTo(240);
	await flushMicro();
	const targetAfterScroll = Sortable.getVirtualSession().target;
	assert.equal(targetAfterScroll.beforeKey, 'L-k7', 'landing computed on global offsets after scroll');
	assert.equal(targetAfterScroll.commitIndex, 6);

	// Let the pending window render apply. The scrolled viewport (top 240,
	// height 200) intersects from logical index 4, so the range is [4,9):
	// pool[2] — the original drag node — is rebound to keys[4+2] = L-k6.
	await world.resolveAllRenders();
	const originalNode = drag.node;
	const list = world.lists.get('L');
	assert.equal(list.windowStart, 4, 'final applied window starts at global index 4');
	assert.equal(Sortable.getVirtualSession().windowStart, 4, 'session exposes adapter window start');
	assert.equal(list.binding.get(originalNode), `L-k${list.windowStart + 2}`, 'same li node recycled to another key');
	assert.equal(list.binding.get(originalNode), 'L-k6');
	assert.notEqual(list.binding.get(originalNode), 'L-k2', 'recycled node no longer binds the dragged key');
	assert.equal(list.nodeByKey.has('L-k2'), false, 'dragged key scrolled out of window');
	assert.equal(Sortable.getVirtualSession().key, 'L-k2', 'session identity stays the stable key');
	assert.equal(ghost.getAttribute('data-key'), 'L-k2', 'preview unaffected by recycling');
	assert.equal(originalNode.parentNode, el, 'Sortable never moved the recycled node itself');

	// Commit.
	await commitFallback(h, s, 150, 234);
	assert.equal(world.moveCalls.length, 1, 'exactly one move call on commit');
	assert.deepEqual(world.moveCalls[0], { key: 'L-k2', targetList: 'L', beforeKey: 'L-k7' });
	const initialT1 = Array.from({ length: 20 }, (_, i) => `L-k${i}`);
	assert.deepEqual(world.sequence('L'), expectedMoveSequence(initialT1, world.moveCalls[0]), 'final logical sequence matches move');
	assert.equal(world.sequence('L').indexOf('L-k2'), 6);

	const endEvt = world.eventLog.filter((e) => e.type === 'end').pop();
	assert.equal(endEvt.oldIndex, 2);
	assert.equal(endEvt.newIndex, 6);
	assert.equal(endEvt.oldKey, 'L-k2');
	assert.equal(endEvt.newKey, 'L-k7');
	const changeIdx = world.eventLog.filter((e) => e.type === 'change').map((e) => e.newIndex);
	assert.ok(changeIdx.includes(6), 'change events carry global newIndex');

	assert.equal(Sortable.getVirtualSession(), null, 'session cleared after commit');
	assert.equal(ghost.parentNode, null, 'ghost removed');

	destroyAll([s]);
	assert.equal(el.listenerCount('pointerdown'), 0, 'pointerdown listener removed on destroy');
});

/* =========================================================================
 * Scenario 2: multiple windows, out-of-order render completion must not
 * pull the landing point back to the old window.
 * ======================================================================= */
test('multi-window scroll: late old-window render cannot regress global landing', async () => {
	const h = new Harness();
	installGlobals(h);
	const world = new VirtualWorld(h);
	const el = makeListEl(h, 'windows', { top: 100, left: 0, width: 300, height: 200 });
	world.addList('L', el, 60, { top: 100, left: 0, width: 300, height: 200 });

	const s = new Sortable(el, {
		direction: 'vertical', forceFallback: true, scroll: false, animation: 0,
		virtual: world.adapterFor('L')
	});
	attachEventLog(world, [['L', s]], 'windows');

	const drag = await startFallbackDrag(h, world, 'L', 'L-k2');

	// Park pointer at the bottom edge of the viewport at scrollTop 0.
	const bottomY = 100 + 200 - 6; // 294
	pointerMove(h, 150, bottomY);
	await pumpOver(s);
	const reqEarly = world.renderCalls[world.renderCalls.length - 1];
	assert.ok(reqEarly, 'engine requested a window render');
	assert.equal(Sortable.getVirtualSession().target.beforeKey, 'L-k4');

	// Scroll several frames down; each frame recomputes the global landing
	// and requests a later window.
	world.lists.get('L').scrollTo(600);
	await flushMicro();
	await pumpOver(s);
	const reqLate = world.renderCalls[world.renderCalls.length - 1];
	assert.notEqual(reqLate.seq, reqEarly.seq, 'a newer render request was issued');
	assert.equal(Sortable.getVirtualSession().target.beforeKey, 'L-k15');
	assert.equal(Sortable.getVirtualSession().target.commitIndex, 14);

	// Later window completes FIRST.
	reqLate.resolve();
	await tick(5);
	await flushMicro();
	assert.equal(Sortable.getVirtualSession().target.commitIndex, 14);

	const changesBeforeEarlyResolve = world.eventLog.filter((e) => e.type === 'change').length;
	const lastChangeBeforeStale = world.eventLog.filter((e) => e.type === 'change').pop();
	assert.equal(lastChangeBeforeStale.newIndex, 14);

	// The EARLY (old) window resolves late — its token is stale and must be
	// ignored by the engine: no re-target, no regressive change event.
	reqEarly.resolve();
	await tick(5);
	await flushMicro();
	const session = Sortable.getVirtualSession();
	assert.ok(session, 'session still active');
	assert.equal(session.target.beforeKey, 'L-k15', 'landing not pulled back to old window');
	assert.equal(session.target.commitIndex, 14);
	assert.equal(world.eventLog.filter((e) => e.type === 'change').length, changesBeforeEarlyResolve,
		'stale old-window render emitted no change event');
	const lastChangeAfterStale = world.eventLog.filter((e) => e.type === 'change').pop();
	assert.equal(lastChangeAfterStale.newIndex, 14, 'last global landing stays at the deep index');

	// Commit at the deep global position.
	await commitFallback(h, s, 150, bottomY);
	assert.equal(world.moveCalls.length, 1);
	assert.deepEqual(world.moveCalls[0], { key: 'L-k2', targetList: 'L', beforeKey: 'L-k15' });
	const initial = Array.from({ length: 60 }, (_, i) => `L-k${i}`);
	assert.deepEqual(world.sequence('L'), expectedMoveSequence(initial, world.moveCalls[0]));
	assert.equal(world.sequence('L').indexOf('L-k2'), 14);

	const endEvt = world.eventLog.filter((e) => e.type === 'end').pop();
	assert.equal(endEvt.oldIndex, 2);
	assert.equal(endEvt.newIndex, 14);
	assert.equal(endEvt.oldKey, 'L-k2');
	assert.equal(endEvt.newKey, 'L-k15');

	destroyAll([s]);
});

/* =========================================================================
 * Scenario 3: two virtual columns, accepted cross-list drag (fallback)
 * ======================================================================= */
test('two columns: accepted cross-list move commits once with global indices/keys', async () => {
	const h = new Harness();
	installGlobals(h);
	const world = new VirtualWorld(h);
	const leftEl = makeListEl(h, 'left', { top: 120, left: 0, width: 200, height: 220 });
	const rightEl = makeListEl(h, 'right', { top: 120, left: 240, width: 200, height: 220 });
	world.addList('L', leftEl, 12, { top: 120, left: 0, width: 200, height: 220 });
	world.addList('R', rightEl, 12, { top: 120, left: 240, width: 200, height: 220 });

	const opts = { direction: 'vertical', forceFallback: true, scroll: false, animation: 0, group: { name: 'board' } };
	const sL = new Sortable(leftEl, Object.assign({}, opts, { virtual: world.adapterFor('L') }));
	const sR = new Sortable(rightEl, Object.assign({}, opts, { virtual: world.adapterFor('R') }));
	attachEventLog(world, [['L', sL], ['R', sR]], 'cross-ok');

	const drag = await startFallbackDrag(h, world, 'L', 'L-k3');
	assert.equal(Sortable.getVirtualSession().originIndex, 3);

	// Pointer inside the right viewport (top 120, height 220) at clientY 320
	// -> logical contentY 200 -> boundary before R-k4 (mid of R-k3 is 180,
	// mid of R-k4 is 232).
	const rx = 240 + 100; // 340, inside [240,440]
	const ry = 120 + 200; // 320, inside [120,340]
	pointerMove(h, rx, ry);
	await pumpOver(sL);
	const session = Sortable.getVirtualSession();
	assert.equal(session.target.listId, 'R', 'cross-list target resolved');
	assert.equal(session.target.beforeKey, 'R-k4');
	assert.equal(session.target.commitIndex, 4);

	await commitFallback(h, sL, rx, ry);

	assert.equal(world.moveCalls.length, 1, 'single commit move');
	assert.deepEqual(world.moveCalls[0], { key: 'L-k3', targetList: 'R', beforeKey: 'R-k4' });
	assert.deepEqual(world.sequence('L'), ['L-k0', 'L-k1', 'L-k2', 'L-k4', 'L-k5', 'L-k6', 'L-k7', 'L-k8', 'L-k9', 'L-k10', 'L-k11']);
	assert.deepEqual(world.sequence('R'), ['R-k0', 'R-k1', 'R-k2', 'R-k3', 'L-k3', 'R-k4', 'R-k5', 'R-k6', 'R-k7', 'R-k8', 'R-k9', 'R-k10', 'R-k11']);

	const addEvt = world.eventLog.find((e) => e.type === 'add');
	assert.ok(addEvt, 'add event fired on target list');
	assert.equal(addEvt.listId, 'R');
	assert.equal(addEvt.oldIndex, 3);
	assert.equal(addEvt.newIndex, 4);
	assert.equal(addEvt.oldKey, 'L-k3');
	assert.equal(addEvt.key, 'L-k3');
	assert.equal(addEvt.newKey, 'R-k4');
	const removeEvt = world.eventLog.find((e) => e.type === 'remove');
	assert.ok(removeEvt && removeEvt.listId === 'L');
	const endEvt = world.eventLog.filter((e) => e.type === 'end').pop();
	assert.equal(endEvt.listId, 'L');
	assert.equal(endEvt.newIndex, 4);
	assert.equal(endEvt.newKey, 'R-k4');
	assert.ok(endEvt.virtualCommitted);

	destroyAll([sL, sR]);
});

/* =========================================================================
 * Scenario 4: group pull/put and onMove rejection across virtual lists
 * ======================================================================= */
test('cross-column rejection: group put:false refuses target; no move, data intact', async () => {
	const h = new Harness();
	installGlobals(h);
	const world = new VirtualWorld(h);
	const leftEl = makeListEl(h, 'rej-left', { top: 120, left: 0, width: 200, height: 220 });
	const rightEl = makeListEl(h, 'rej-right', { top: 120, left: 240, width: 200, height: 220 });
	world.addList('L', leftEl, 12, { top: 120, left: 0, width: 200, height: 220 });
	world.addList('R', rightEl, 12, { top: 120, left: 240, width: 200, height: 220 });

	const sL = new Sortable(leftEl, {
		direction: 'vertical', forceFallback: true, scroll: false, animation: 0,
		group: { name: 'board' }, virtual: world.adapterFor('L')
	});
	const sR = new Sortable(rightEl, {
		direction: 'vertical', forceFallback: true, scroll: false, animation: 0,
		group: { name: 'board', put: false }, virtual: world.adapterFor('R')
	});
	attachEventLog(world, [['L', sL], ['R', sR]], 'reject-put');

	const beforeL = world.sequence('L');
	const beforeR = world.sequence('R');
	await startFallbackDrag(h, world, 'L', 'L-k2');

	// Pointer genuinely over the put:false right column (inside its rect).
	pointerMove(h, 340, 320);
	await pumpOver(sL);
	const session = Sortable.getVirtualSession();
	assert.equal(session.target.listId, 'L', 'rejected right column falls back to origin target');
	assert.equal(session.target.beforeKey, 'L-k2');
	assert.ok(!world.eventLog.some((e) => e.type === 'change' && e.listId === 'R'), 'no change event on rejected list');

	await commitFallback(h, sL, 340, 320);
	assert.equal(world.moveCalls.length, 0, 'rejected cross drop commits no move');
	assert.deepEqual(world.sequence('L'), beforeL);
	assert.deepEqual(world.sequence('R'), beforeR);
	const endEvt = world.eventLog.filter((e) => e.type === 'end').pop();
	assert.equal(endEvt.newIndex, 2);
	assert.ok(!endEvt.virtualCommitted);

	destroyAll([sL, sR]);
});

test('cross-column rejection: source group pull:false refuses the pull', async () => {
	const h = new Harness();
	installGlobals(h);
	const world = new VirtualWorld(h);
	const leftEl = makeListEl(h, 'pull-left', { top: 120, left: 0, width: 200, height: 220 });
	const rightEl = makeListEl(h, 'pull-right', { top: 120, left: 240, width: 200, height: 220 });
	world.addList('L', leftEl, 12, { top: 120, left: 0, width: 200, height: 220 });
	world.addList('R', rightEl, 12, { top: 120, left: 240, width: 200, height: 220 });

	const sL = new Sortable(leftEl, {
		direction: 'vertical', forceFallback: true, scroll: false, animation: 0,
		group: { name: 'board', pull: false }, virtual: world.adapterFor('L')
	});
	const sR = new Sortable(rightEl, {
		direction: 'vertical', forceFallback: true, scroll: false, animation: 0,
		group: { name: 'board' }, virtual: world.adapterFor('R')
	});

	await startFallbackDrag(h, world, 'L', 'L-k1');
	pointerMove(h, 340, 300);
	await pumpOver(sL);
	assert.equal(Sortable.getVirtualSession().target.listId, 'L');
	await commitFallback(h, sL, 340, 300);
	assert.equal(world.moveCalls.length, 0);
	assert.deepEqual(world.sequence('R'), Array.from({ length: 12 }, (_, i) => `R-k${i}`));
	assert.deepEqual(world.sequence('L'), Array.from({ length: 12 }, (_, i) => `L-k${i}`));
	destroyAll([sL, sR]);
});

test('move rule: onMove returning false rejects that exact landing; no commit move', async () => {
	const h = new Harness();
	installGlobals(h);
	const world = new VirtualWorld(h);
	const el = makeListEl(h, 'onmove', { top: 100, left: 0, width: 300, height: 200 });
	world.addList('L', el, 12, { top: 100, left: 0, width: 300, height: 200 });

	let moveEvents = 0;
	const s = new Sortable(el, {
		direction: 'vertical', forceFallback: true, scroll: false, animation: 0,
		virtual: world.adapterFor('L'),
		onMove(evt) {
			moveEvents++;
			const relatedKey = evt.related && evt.related.getAttribute && evt.related.getAttribute('data-key');
			if (relatedKey === 'L-k4') return false; // reject landing before L-k4
			return true;
		}
	});
	el.addEventListener('move', () => { /* the DOM move event also fires */ });

	await startFallbackDrag(h, world, 'L', 'L-k2');
	// contentY ~190 -> boundary before L-k4 (k4 node is in the initial window).
	pointerMove(h, 150, 290);
	await pumpOver(s);
	assert.ok(moveEvents >= 1, 'onMove hook invoked');
	assert.equal(Sortable.getVirtualSession().target.beforeKey, 'L-k2', 'rejected placement keeps origin target');

	await commitFallback(h, s, 150, 290);
	assert.equal(world.moveCalls.length, 0, 'onMove rejection prevents the commit move');
	assert.deepEqual(world.sequence('L'), Array.from({ length: 12 }, (_, i) => `L-k${i}`));
	destroyAll([s]);
});

/* =========================================================================
 * Scenario 5: cancel paths never call move and never touch app data
 * ======================================================================= */
test('cancel: pointercancel commits nothing and cleans up', async () => {
	const h = new Harness();
	installGlobals(h);
	const world = new VirtualWorld(h);
	const el = makeListEl(h, 'cancel-pc', { top: 100, left: 0, width: 300, height: 200 });
	world.addList('L', el, 12, { top: 100, left: 0, width: 300, height: 200 });
	const before = world.sequence('L');
	const s = new Sortable(el, { direction: 'vertical', forceFallback: true, scroll: false, animation: 0, virtual: world.adapterFor('L') });
	attachEventLog(world, [['L', s]], 'cancel-pc');

	const drag = await startFallbackDrag(h, world, 'L', 'L-k1');
	pointerMove(h, 150, 280); // in-view landing before L-k4
	await pumpOver(s);
	assert.notEqual(Sortable.getVirtualSession().target.beforeKey, 'L-k1');

	await cancelFallback(h, s, 'pointercancel');
	assert.equal(world.moveCalls.length, 0, 'cancel must not call move');
	assert.deepEqual(world.sequence('L'), before, 'app data untouched');
	assert.equal(Sortable.getVirtualSession(), null);
	assert.equal(Sortable.ghost, null, 'ghost cleaned');
	const endEvt = world.eventLog.filter((e) => e.type === 'end').pop();
	assert.ok(endEvt.virtualCanceled);
	assert.equal(drag.node.parentNode, el, 'original node left in place');
	destroyAll([s]);
});

test('cancel: Escape key cancels the drag', async () => {
	const h = new Harness();
	installGlobals(h);
	const world = new VirtualWorld(h);
	const el = makeListEl(h, 'cancel-esc', { top: 100, left: 0, width: 300, height: 200 });
	world.addList('L', el, 12, { top: 100, left: 0, width: 300, height: 200 });
	const before = world.sequence('L');
	const s = new Sortable(el, { direction: 'vertical', forceFallback: true, scroll: false, animation: 0, virtual: world.adapterFor('L') });
	const keydownAfterConstruct = h.doc.listenerCount('keydown'); // MultiDrag plugin listens too

	await startFallbackDrag(h, world, 'L', 'L-k2');
	pointerMove(h, 150, 300);
	await pumpOver(s);
	await cancelFallback(h, s, 'escape');
	assert.equal(world.moveCalls.length, 0);
	assert.deepEqual(world.sequence('L'), before);
	assert.equal(Sortable.getVirtualSession(), null);
	// Our session Escape listener is removed; only the plugin's own baseline remains.
	assert.equal(h.doc.listenerCount('keydown'), keydownAfterConstruct, 'session keydown listener removed');
	destroyAll([s]);
	assert.equal(h.doc.listenerCount('keydown'), 0, 'plugin keydown listener removed on destroy');
});

/* =========================================================================
 * Scenario 6: adapter deletes the dragged entry mid-drag -> abort + cleanup
 * ======================================================================= */
test('item deleted during drag: session ends, no move, deleted key not rebuilt', async () => {
	const h = new Harness();
	installGlobals(h);
	const world = new VirtualWorld(h);
	const el = makeListEl(h, 'deleted', { top: 100, left: 0, width: 300, height: 200 });
	world.addList('L', el, 20, { top: 100, left: 0, width: 300, height: 200 });
	const s = new Sortable(el, { direction: 'vertical', forceFallback: true, scroll: false, animation: 0, virtual: world.adapterFor('L') });
	attachEventLog(world, [['L', s]], 'deleted');

	await startFallbackDrag(h, world, 'L', 'L-k2');
	pointerMove(h, 150, 300);
	await pumpOver(s);
	assert.ok(Sortable.getVirtualSession());

	const rendersAtDelete = world.renderCalls.length;
	world.deleteKey('L', 'L-k2');
	assert.equal(world.sequence('L').includes('L-k2'), false);

	// Next over/scroll evaluation notices the missing stable key.
	s._onDragOver({ type: 'pointermove', clientX: 150, clientY: 300, target: el, rootEl: el, cancelable: true, preventDefault() {}, stopPropagation() {} });
	await s._virtualCommitPromise;
	await tick(3);

	assert.equal(world.moveCalls.length, 0, 'deletion abort never commits move');
	assert.equal(Sortable.getVirtualSession(), null);
	assert.equal(Sortable.ghost, null, 'preview ghost removed');
	const endEvt = world.eventLog.filter((e) => e.type === 'end').pop();
	assert.ok(endEvt.virtualDeleted, 'end event flags virtualDeleted');
	assert.equal(endEvt.key, 'L-k2');
	// The engine must not have requested a fresh range just to rebuild k2.
	const rendersAfterDelete = world.renderCalls.slice(rendersAtDelete);
	assert.equal(rendersAfterDelete.length, 0, 'no render request issued after the deleted item was noticed');
	assert.deepEqual(world.sequence('L'), Array.from({ length: 19 }, (_, i) => `L-k${i < 2 ? i : i + 1}`));
	destroyAll([s]);
});

/* =========================================================================
 * Scenario 7: native HTML drag-and-drop path across two virtual columns
 * ======================================================================= */
test('native DnD path: dragstart/dragover/drop/dragend drive the same key engine', async () => {
	const h = new Harness();
	installGlobals(h);
	const world = new VirtualWorld(h);
	const leftEl = makeListEl(h, 'native-left', { top: 120, left: 0, width: 200, height: 220 });
	const rightEl = makeListEl(h, 'native-right', { top: 120, left: 240, width: 200, height: 220 });
	world.addList('L', leftEl, 12, { top: 120, left: 0, width: 200, height: 220 });
	world.addList('R', rightEl, 12, { top: 120, left: 240, width: 200, height: 220 });

	const opts = { direction: 'vertical', animation: 0, group: { name: 'native-board' } };
	const sL = new Sortable(leftEl, Object.assign({}, opts, { virtual: world.adapterFor('L') }));
	const sR = new Sortable(rightEl, Object.assign({}, opts, { virtual: world.adapterFor('R') }));
	attachEventLog(world, [['L', sL], ['R', sR]], 'native');
	assert.equal(sL.nativeDraggable, true, 'harness supports native draggable');

	const drag = await startNativeDrag(h, world, 'L', 'L-k2');
	assert.equal(drag.dt.getData('Text'), 'L-k2', 'default setData populated from dragged entry');
	assert.ok(Sortable.getVirtualSession() && Sortable.getVirtualSession().key === 'L-k2');

	// Native dragover over the right column -> landing before R-k4.
	const rx = 340, ry = 120 + 170; // contentY 170 -> boundary before R-k4 (mid k3=180? compute below)
	dispatchOver(h, rightEl, rx, 300, drag.dt);
	await flushMicro();
	let session = Sortable.getVirtualSession();
	assert.equal(session.target.listId, 'R');
	// y=300 -> contentY = 300-120 = 180; mid of R-k3 ([152,208]) is 180:
	// boundary rule uses strict `< mid`, so 180 falls into k4 -> before R-k4.
	assert.equal(session.target.beforeKey, 'R-k4');

	await commitNative(h, sL, h.doc, rx, 300, drag.dt, drag.node);
	assert.equal(world.moveCalls.length, 1, 'native commit calls move exactly once');
	assert.deepEqual(world.moveCalls[0], { key: 'L-k2', targetList: 'R', beforeKey: 'R-k4' });
	assert.deepEqual(world.sequence('R').slice(0, 6), ['R-k0', 'R-k1', 'R-k2', 'R-k3', 'L-k2', 'R-k4']);
	assert.equal(world.sequence('L').length, 11);
	const endEvt = world.eventLog.filter((e) => e.type === 'end').pop();
	assert.equal(endEvt.oldIndex, 2);
	assert.equal(endEvt.newIndex, 4);
	assert.equal(endEvt.oldKey, 'L-k2');
	assert.equal(endEvt.newKey, 'R-k4');
	assert.equal(Sortable.getVirtualSession(), null);

	destroyAll([sL, sR]);
});

/* =========================================================================
 * Scenario 7b: native drag canceled by dragend without a preceding drop
 * (e.g. Esc / release outside any drop target) -> no move, clean teardown.
 * ======================================================================= */
test('native DnD cancel: dragend without drop cancels and calls no move', async () => {
	const h = new Harness();
	installGlobals(h);
	const world = new VirtualWorld(h);
	const leftEl = makeListEl(h, 'native-cancel-left', { top: 120, left: 0, width: 200, height: 220 });
	const rightEl = makeListEl(h, 'native-cancel-right', { top: 120, left: 240, width: 200, height: 220 });
	world.addList('L', leftEl, 12, { top: 120, left: 0, width: 200, height: 220 });
	world.addList('R', rightEl, 12, { top: 120, left: 240, width: 200, height: 220 });

	const sL = new Sortable(leftEl, { direction: 'vertical', animation: 0, group: { name: 'nc-board' }, virtual: world.adapterFor('L') });
	const sR = new Sortable(rightEl, { direction: 'vertical', animation: 0, group: { name: 'nc-board' }, virtual: world.adapterFor('R') });
	attachEventLog(world, [['L', sL], ['R', sR]], 'native-cancel');

	const beforeL = world.sequence('L');
	const beforeR = world.sequence('R');
	const drag = await startNativeDrag(h, world, 'L', 'L-k1');
	dispatchOver(h, rightEl, 340, 320, drag.dt);
	await flushMicro();
	assert.equal(Sortable.getVirtualSession().target.listId, 'R', 'hovered right column before cancel');

	// Browser ends the native drag with dragend and NO drop event.
	h.dispatch(drag.node, 'dragend', { type: 'dragend', target: drag.node, dataTransfer: drag.dt });
	await sL._virtualCommitPromise;
	await tick(5);

	assert.equal(world.moveCalls.length, 0, 'native cancel must not call move');
	assert.deepEqual(world.sequence('L'), beforeL);
	assert.deepEqual(world.sequence('R'), beforeR);
	assert.equal(Sortable.getVirtualSession(), null);
	const endEvt = world.eventLog.filter((e) => e.type === 'end').pop();
	assert.ok(endEvt && endEvt.virtualCanceled);
	destroyAll([sL, sR]);
});

/* =========================================================================
 * Scenario 8: edge AutoScroll moves the global landing across windows and
 * all scroll timers/listeners are torn down after commit.
 * ======================================================================= */
test('AutoScroll: edge pointer scrolls frames; global target follows; cleanup stops timers', async () => {
	const h = new Harness();
	installGlobals(h);
	const world = new VirtualWorld(h);
	const el = makeListEl(h, 'autoscroll', { top: 100, left: 0, width: 300, height: 200 });
	world.addList('L', el, 80, { top: 100, left: 0, width: 300, height: 200 });

	const docListenersBefore = h.doc.listenerSnapshot();
	const s = new Sortable(el, {
		direction: 'vertical', forceFallback: true, animation: 0,
		scroll: true, scrollSensitivity: 60, scrollSpeed: 24,
		virtual: world.adapterFor('L')
	});
	attachEventLog(world, [['L', s]], 'autoscroll');

	const drag = await startFallbackDrag(h, world, 'L', 'L-k2');
	// Pointer parked in the bottom edge zone of the viewport.
	const edgeY = 296;
	pointerMove(h, 150, edgeY);

	// AutoScroll interval advances scrollTop; scroll frames re-target via the
	// engine's scroll listener. Also drive one deterministic over evaluation
	// at the parked edge pointer so the last pointer position is current.
	await waitFor(() => el.scrollTop > 40, { timeout: 800 });
	await pumpOver(s);
	await waitFor(() => {
		const sess = Sortable.getVirtualSession();
		return !!(sess && sess.active && sess.target.commitIndex > 6);
	}, { timeout: 1200 });

	const scrolledSession = Sortable.getVirtualSession();
	assert.ok(scrolledSession && scrolledSession.active);
	assert.ok(scrolledSession.target.commitIndex > 6, `global landing advanced across windows (got ${scrolledSession.target.commitIndex})`);
	assert.ok(world.renderCalls.some((r) => r.start > 0), 'window render requested for scrolled range');
	assert.ok(el.scrollTop > 120, 'AutoScroll produced multiple scroll frames');

	const scrollAtCommit = el.scrollTop;
	await commitFallback(h, s, 150, edgeY);
	assert.equal(world.moveCalls.length, 1, 'commit after autoscroll calls move once');
	const call = world.moveCalls[0];
	assert.equal(call.key, 'L-k2');
	assert.equal(call.targetList, 'L');
	// Final sequence must match the single move.
	const initial = Array.from({ length: 80 }, (_, i) => `L-k${i}`);
	assert.deepEqual(world.sequence('L'), expectedMoveSequence(initial, call));

	// AutoScroll intervals must be cleared: scroll position freezes.
	await tick(120);
	assert.equal(el.scrollTop, scrollAtCommit, 'no runaway AutoScroll interval after drop');

	destroyAll([s]);
	await tick(40);
	assert.deepEqual(h.doc.listenerSnapshot(), docListenersBefore, 'no residual document listeners after destroy');
	assert.equal(el.listenerCount('pointerdown'), 0);
});

/* =========================================================================
 * Scenario 9: ordinary (non-virtual) list still uses the legacy path and
 * the virtual hooks are inert — compatibility guard.
 * ======================================================================= */
test('compatibility: ordinary list without virtual adapter keeps node identity path', async () => {
	const h = new Harness();
	installGlobals(h);
	const el = makeListEl(h, 'ordinary', { top: 100, left: 0, width: 300, height: 240 });
	const keys = ['o0', 'o1', 'o2', 'o3', 'o4'];
	const nodes = keys.map((k, i) => {
		const li = h.doc.createElement('li');
		li.setAttribute('data-key', k);
		li.className = 'o-item';
		li.style.height = '48px';
		const span = h.doc.createElement('span');
		span.textContent = k;
		li.appendChild(span);
		li._itemLayout = { top: i * 48, height: 48 };
		li.clientHeight = 48;
		el.appendChild(li);
		return li;
	});
	el._view = { top: 100, left: 0, width: 300, height: 240 };
	el.clientWidth = 300; el.clientHeight = 240; el._scrollHeight = 240;
	h.registerList(el);

	let updated = 0;
	const s = new Sortable(el, {
		direction: 'vertical', forceFallback: true, scroll: false, animation: 0,
		onUpdate() { updated++; }
	});
	assert.equal(s._virtualAdapter, null, 'no virtual adapter normalized');
	assert.equal(Sortable.getVirtualSession(), null);

	// Drag o0 down past o2 using the fallback engine + deterministic emulation.
	const first = nodes[0].getBoundingClientRect();
	const sx = 150, sy = Math.round(first.top + first.height / 2);
	h.dispatch(nodes[0], 'pointerdown', { clientX: sx, clientY: sy, button: 0, pointerType: 'mouse', cancelable: true });
	h.dispatch(h.doc, 'pointermove', { clientX: sx + 2, clientY: sy + 2, pointerType: 'mouse', cancelable: true });
	await tick(8);
	assert.ok(Sortable.active === s, 'ordinary drag became active');

	// Move to the middle of o3's slot (global DOM geometry, fixed heights).
	const target = nodes[3].getBoundingClientRect();
	const ty = Math.round(target.top + target.height / 2) + 4;
	pointerMove(h, 150, ty);
	await pumpOver(s);
	await tick(60); // let the 50ms emulate interval run once too

	h.dispatch(h.doc, 'pointerup', { clientX: 150, clientY: ty, button: 0, pointerType: 'mouse' });
	await tick(20);
	assert.equal(Sortable.getVirtualSession(), null);
	assert.ok(updated >= 1, 'ordinary list fired update via legacy path');
	// The legacy path physically reordered nodes; data-id order changed.
	const domKeys = Array.from(el.children).map((n) => n.getAttribute('data-key'));
	assert.notDeepEqual(domKeys, keys, 'ordinary DOM reorder happened');
	destroyAll([s]);
	assert.equal(el.listenerCount('pointerdown'), 0);
});

/* -------------------------------------------------------------------------
 * Run all scenarios sequentially.
 * ---------------------------------------------------------------------- */

async function cleanupAllHarnesses() {
	// Destroy every Sortable the scenarios created so a failed assertion can
	// never leave the module-global drag session / timers / listeners behind
	// and contaminate later scenarios.
	for (const h of harnesses) {
		for (const el of h.lists) {
			let s = null;
			try { s = Sortable.get(el); } catch (e) { s = null; }
			if (s) {
				try { s.destroy(); } catch (e) { /* best-effort teardown */ }
			}
		}
	}
	await tick(20);
}

async function main() {
	// Install the harness globals BEFORE loading the component bundle, since
	// the UMD bundle captures feature detection (draggable / pointer-events)
	// at factory evaluation.
	const bootHarness = new Harness();
	installGlobals(bootHarness);
	Sortable = require('../Sortable.js');

	// The boot harness owns the module-level permanent document listeners
	// (click capture / touchmove). Scenarios build their own harnesses and
	// swap globals; the component resolves document/window lazily per call.
	let passed = 0;
	const failures = [];
	const started = Date.now();

	for (const t of tests) {
		process.stdout.write(`- ${t.name} ... `);
		try {
			await t.fn();
			passed++;
			process.stdout.write('PASS\n');
		} catch (err) {
			failures.push({ name: t.name, err });
			process.stdout.write('FAIL\n');
			console.error(`  ✗ ${t.name}`);
			console.error(err && err.stack ? err.stack : err);
		} finally {
			await cleanupAllHarnesses();
		}
	}

	console.log('');
	console.log(`task_support/feature.test.cjs: ${passed}/${tests.length} scenarios passed in ${Date.now() - started}ms`);
	if (failures.length) {
		console.error(`FEATURE_TEST_FAILED (${failures.length} failure(s))`);
		process.exitCode = 1;
	} else {
		console.log('FEATURE_TEST_OK');
	}
}

main().catch((err) => {
	console.error(err && err.stack ? err.stack : err);
	console.error('FEATURE_TEST_FAILED (runner error)');
	process.exitCode = 1;
});
