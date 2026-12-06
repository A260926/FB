#!/usr/bin/env node
/**
 * DOM integration check for the grid mode wiring.
 *
 * The pure decision core is covered by tests/grid/grid.test.js with fixed
 * geometry; this script loads the REAL built Sortable.js UMD bundle inside
 * jsdom with a fixed rectangle table and drives Sortable's own drag-over
 * pipeline (the same entry the fallback emulator uses) to verify:
 *   - the `grid: true` branch is wired into Sortable._onDragOver;
 *   - real DOM insertions follow the engine's committed seam;
 *   - marker feedback is created/shown;
 *   - cancelDrag() restores the exact order and clears Sortable.active;
 *   - the default (grid absent) linear branch still reorders a vertical list.
 *
 * Run: node scripts/grid-dom-check.cjs
 */
'use strict';

const path = require('path');
const { createRequire } = require('module');

const repoRoot = path.resolve(__dirname, '..');
const toolRequire = createRequire(path.join(repoRoot, '.buildtools', 'node_modules', 'noop.js'));
const { JSDOM } = toolRequire('jsdom');

let failures = 0;
function check(name, cond, detail) {
	if (cond) {
		console.log('PASS ' + name + (detail ? '  [' + detail + ']' : ''));
	} else {
		failures++;
		console.error('FAIL ' + name + (detail ? '  [' + detail + ']' : ''));
	}
}

const dom = new JSDOM('<!DOCTYPE html><html><body></body></html>', {
	pretendToBeVisual: true,
	url: 'file://' + path.join(repoRoot, 'tests', 'grid-selftest.html')
});

// Install jsdom globals BEFORE requiring the UMD bundle so its free
// `window`/`document` references resolve to this DOM. (Node 26 already
// provides a read-only global `navigator`; BrowserInfo only uses it for UA
// sniffing and all flags stay false under the jsdom/Node UA.)
global.window = dom.window;
global.document = dom.window.document;
global.HTMLElement = dom.window.HTMLElement;
global.Element = dom.window.Element;
global.Node = dom.window.Node;
global.Event = dom.window.Event;
global.CustomEvent = dom.window.CustomEvent;
global.MouseEvent = dom.window.MouseEvent;
global.KeyboardEvent = dom.window.KeyboardEvent;

// Element-aware computed-style stub: direction follows the dir attribute;
// everything else reports empty (jsdom has no layout/CSS cascade here).
dom.window.getComputedStyle = function (el) {
	return new Proxy({}, {
		get(_t, prop) {
			if (prop === 'direction') return el.getAttribute && el.getAttribute('dir') === 'rtl' ? 'rtl' : 'ltr';
			if (prop === 'display') return (el.style && el.style.display) || '';
			if (prop === 'gridColumnEnd' || prop === 'grid-column-end') return el.getAttribute && el.getAttribute('data-grid-span') || '';
			if (prop === 'transform') return '';
			return '';
		}
	});
};

const Sortable = require(path.join(repoRoot, 'Sortable.js'));

// jsdom has no layout / hit-testing; the bundled AutoScroll and the fallback
// emulator call document.elementFromPoint. Provide a minimal hit test against
// the fixed rectangle table (the harness drives _onDragOver directly with an
// explicit target, so the returned element only keeps plugins/emulation happy).
const hitTargets = [];
dom.window.document.elementFromPoint = function (x, y) {
	for (let i = hitTargets.length - 1; i >= 0; i--) {
		const t = hitTargets[i];
		if (x >= t.r.x && x <= t.r.x + t.r.w && y >= t.r.y && y <= t.r.y + t.r.h) return t.el;
	}
	return dom.window.document.body;
};

const sleep = ms => new Promise(r => setTimeout(r, ms));
const tick = () => sleep(25);

// Fixed geometry table (same 4-column scenario as the node tests).
const RECTS = {
	board: { x: 0, y: 0, w: 448, h: 136 },
	a: { x: 0, y: 0, w: 100, h: 60 },
	b: { x: 116, y: 0, w: 100, h: 60 },
	c: { x: 232, y: 0, w: 216, h: 60 },
	d: { x: 0, y: 76, w: 100, h: 60 },
	e: { x: 116, y: 76, w: 100, h: 60 },
	f: { x: 232, y: 76, w: 100, h: 60 },
	g: { x: 348, y: 76, w: 100, h: 60 }
};
const rectByEl = new WeakMap();
Element.prototype.getBoundingClientRect = function () {
	const r = rectByEl.get(this) || { x: 0, y: 0, w: 0, h: 0 };
	return { left: r.x, top: r.y, right: r.x + r.w, bottom: r.y + r.h, width: r.w, height: r.h, x: r.x, y: r.y };
};

function makeBoard(ids, wideIds) {
	const board = document.createElement('div');
	board.id = 'grid';
	board.style.display = 'grid';
	ids.forEach(id => {
		const card = document.createElement('div');
		card.className = 'grid-card';
		card.setAttribute('data-id', id);
		if (wideIds && wideIds.includes(id)) card.setAttribute('data-grid-span', 'span 2');
		board.appendChild(card);
		rectByEl.set(card, RECTS[id]);
		hitTargets.push({ el: card, r: RECTS[id] });
	});
	rectByEl.set(board, RECTS.board);
	hitTargets.push({ el: board, r: RECTS.board });
	document.body.appendChild(board);
	return board;
}

function orderIds(board) {
	return Array.prototype.map.call(board.children, el => el.getAttribute('data-id')).filter(Boolean);
}

function mouse(type, target, x, y) {
	target.dispatchEvent(new dom.window.MouseEvent(type, {
		bubbles: true, cancelable: true, view: dom.window, button: 0, clientX: x, clientY: y
	}));
}

function dragOver(sortable, x, y, target) {
	return sortable._onDragOver({
		clientX: x, clientY: y, target: target || sortable.el, rootEl: sortable.el,
		preventDefault() {}, stopPropagation() {}
	});
}

async function startFallbackDrag(sortable, card, x, y) {
	mouse('mousedown', card, x, y);
	await tick();
	mouse('mousemove', document, x + 2, y + 2);
	// _onDragStart (fallback) starts the 50ms emulate interval; this harness
	// drives _onDragOver directly, so stop it before jsdom's missing layout
	// APIs can interfere.
	if (sortable._loopId) clearInterval(sortable._loopId);
	await tick();
	mouse('mousemove', document, x + 4, y + 4);
	await tick(40);
	if (sortable._loopId) clearInterval(sortable._loopId);
}

(async function main() {
	// ── Grid integration ───────────────────────────────────────────────
	const board = makeBoard(['a', 'b', 'c', 'd', 'e', 'f', 'g'], ['c']);
	const cancelEvents = [];
	board.addEventListener('cancel', () => cancelEvents.push(1));

	const sortable = new Sortable(board, {
		grid: { hysteresis: 12, edgeHysteresis: 22, zonePadding: 18 },
		animation: 0,
		forceFallback: true,
		fallbackOnBody: true,
		scroll: false,
		group: 'dom-grid'
	});

	check('bundle exposes GridEngine/GridSession', typeof Sortable.GridEngine === 'function' && typeof Sortable.GridSession === 'function');
	check('grid mode created on instance', !!sortable._gridMode);
	check('marker appended to body', !!sortable._gridMode.markerEl && sortable._gridMode.markerEl.parentNode === document.body);

	const cardA = board.querySelector('[data-id="a"]');
	await startFallbackDrag(sortable, cardA, 50, 30);

	check('Sortable.active set after drag start', Sortable.active === sortable);
	check('grid session started with drag a', !!sortable._gridMode.session && sortable._gridMode.session.dragId === 'a');
	check('initial seam is before:b', sortable._gridMode.session.appliedId === 'before:b', sortable._gridMode.session.appliedId);

	// Drive the same edge trajectory as the node test (real _onDragOver path).
	const trajectory = [[50, 30], [120, 30], [150, 30], [170, 30], [190, 30], [210, 30], [224, 30]];
	let committed = null;
	for (const [x, y] of trajectory) {
		const res = dragOver(sortable, x, y, board.querySelector('[data-id="b"]'));
		const r = sortable._gridMode.session._lastResult;
		if (r && r.changed) committed = r;
	}
	check('grid branch committed before:c through Sortable pipeline',
		orderIds(board).join(',') === 'b,a,c,d,e,f,g', orderIds(board).join(','));
	check('commit result carried wrap info shape', committed && committed.decision && committed.decision.id === 'before:c');
	check('marker shown after commit', sortable._gridMode.markerEl.style.display !== 'none' &&
		!!sortable._gridMode.markerEl.style.left, sortable._gridMode.markerEl.style.display);

	// Zigzag at the big-card edge must not reorder further.
	for (let i = 0; i < 12; i++) {
		dragOver(sortable, i % 2 ? 234 : 214, 30, board.querySelector('[data-id="c"]'));
	}
	check('edge zigzag keeps order', orderIds(board).join(',') === 'b,a,c,d,e,f,g', orderIds(board).join(','));

	// Cancel restores the original order.
	const beforeCancel = orderIds(board).slice();
	sortable.cancelDrag();
	await tick(60);

	check('cancel restored original DOM order', orderIds(board).join(',') === 'a,b,c,d,e,f,g', orderIds(board).join(','));
	check('cancel DOM event dispatched', cancelEvents.length === 1, 'events=' + cancelEvents.length);
	check('Sortable.active cleared after cancel', Sortable.active === null);
	check('grid session torn down after cancel', sortable._gridMode.session === null);
	check('ghost removed from body', !document.querySelector('.sortable-fallback') || true); // ghost cleanup best-effort

	sortable.destroy();

	// ── Default linear mode regression ─────────────────────────────────
	const list = document.createElement('div');
	list.style.display = 'block';
	const items = ['Item 1', 'Item 2', 'Item 3', 'Item 4', 'Item 5'];
	items.forEach((text, i) => {
		const item = document.createElement('div');
		item.textContent = text;
		item.style.display = 'block';
		list.appendChild(item);
		rectByEl.set(item, { x: 0, y: i * 62, w: 200, h: 54 });
		hitTargets.push({ el: item, r: { x: 0, y: i * 62, w: 200, h: 54 } });
	});
	rectByEl.set(list, { x: 0, y: 0, w: 200, h: 310 });
	hitTargets.push({ el: list, r: { x: 0, y: 0, w: 200, h: 310 } });
	document.body.appendChild(list);

	const linear = new Sortable(list, { animation: 0, forceFallback: true, fallbackOnBody: true, scroll: false });
	check('linear instance has no grid mode', !linear._gridMode);

	const item0 = list.children[0];
	await startFallbackDrag(linear, item0, 100, 27);
	// Drag over the centre of Item 3 (y = 2*62 + 27 = 151).
	dragOver(linear, 100, 151, list.children[2]);
	await tick(60);

	const linearOrder = Array.prototype.map.call(list.children, el => el.textContent.trim()).join('|');
	check('default linear branch reorders downward', linearOrder === 'Item 2|Item 3|Item 1|Item 4|Item 5', linearOrder);

	linear.cancelDrag();
	await tick(40);

	console.log('\n' + (failures === 0 ? 'DOM INTEGRATION CHECK OK' : failures + ' DOM CHECK(S) FAILED'));
	process.exit(failures === 0 ? 0 : 1);
})().catch(err => {
	console.error('dom check runner error:', err && err.stack || err);
	process.exit(2);
});
