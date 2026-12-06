/*!
 * Automated browser checks for the grid mode integration.
 *
 * Drives the REAL built Sortable (../Sortable.js) through its fallback
 * pointer-event pipeline with synthetic PointerEvents and real layout
 * rectangles (headless Chrome, fixed window size). Seam target coordinates are
 * read from the live GridEngine (i.e. the same fixed-geometry decision core
 * exercised by tests/grid/grid.test.js), so the end-to-end assertions verify
 * that DOM insertion follows the engine's committed seam.
 *
 * Results are rendered into #selftest-results and exposed as
 * window.__SELFTEST_DONE for a CDP/dump-dom runner.
 */
(function () {
	'use strict';

	var results = [];
	var startedAt = Date.now();

	function wait(ms) {
		return new Promise(function (resolve) { setTimeout(resolve, ms); });
	}

	function record(name, ok, detail) {
		results.push({ name: name, ok: !!ok, detail: detail == null ? '' : String(detail) });
		renderResults();
	}

	function renderResults() {
		var el = document.getElementById('selftest-results');
		var pass = results.filter(function (r) { return r.ok; }).length;
		var fail = results.length - pass;
		el.className = 'selftest-results ' + (fail ? 'fail' : 'pass');
		el.textContent = results.map(function (r, i) {
			return (r.ok ? 'PASS' : 'FAIL') + ' ' + (i + 1) + '. ' + r.name + (r.detail ? '  [' + r.detail + ']' : '');
		}).join('\n') + '\n\n' + (fail ? (fail + ' CHECK(S) FAILED') : 'ALL ' + results.length + ' CHECKS PASSED');
		window.__SELFTEST_DONE = { pass: pass, fail: fail, total: results.length, results: results, ms: Date.now() - startedAt };
		document.body.setAttribute('data-selftest', fail ? 'failed' : 'done');
		document.title = 'SELFTEST ' + pass + '/' + results.length + (fail ? ' FAIL' : ' OK');
	}

	function pointerEvent(type, x, y, target) {
		var ev = new PointerEvent(type, {
			bubbles: true,
			cancelable: true,
			composed: true,
			pointerId: 1,
			pointerType: 'mouse',
			isPrimary: true,
			button: 0,
			buttons: type === 'pointerup' ? 0 : 1,
			clientX: x,
			clientY: y
		});
		target.dispatchEvent(ev);
		return ev;
	}

	async function startDrag(cardEl) {
		var r = cardEl.getBoundingClientRect();
		var sx = Math.round(r.left + r.width / 2);
		var sy = Math.round(r.top + r.height / 2);
		pointerEvent('pointerdown', sx, sy, cardEl);
		await wait(30);
		pointerEvent('pointermove', sx + 3, sy + 3, document);
		// Let Sortable's nextTick drag-start + the 50ms emulate interval run.
		await wait(140);
		return { x: sx, y: sy };
	}

	function interpolatePath(from, to, steps) {
		var pts = [];
		for (var i = 1; i <= steps; i++) {
			var t = i / steps;
			pts.push([
				Math.round(from.x + (to.x - from.x) * t),
				Math.round(from.y + (to.y - from.y) * t)
			]);
		}
		return pts;
	}

	async function driveTo(point, from, steps, stepMs) {
		var path = interpolatePath(from || { x: point.x, y: point.y }, point, steps || 8);
		for (var i = 0; i < path.length; i++) {
			pointerEvent('pointermove', path[i][0], path[i][1], document);
			await wait(stepMs || 90);
		}
		return path[path.length - 1];
	}

	async function endDragAt(x, y) {
		pointerEvent('pointerup', x, y, document);
		await wait(220);
	}

	function liveSession(ws) {
		var mode = ws.sortable._gridMode;
		return mode ? mode.session : null;
	}

	function seamPoint(session, id) {
		var seam = session.engine.seams.find(function (s) { return s.id === id; });
		if (!seam) return null;
		return { x: Math.round(seam.anchor.x), y: Math.round(seam.anchor.y), seam: seam };
	}

	function orderSemanticsOk(order, appliedId, dragId) {
		if (appliedId && appliedId.indexOf('before:') === 0) {
			var anchor = appliedId.slice(7);
			var di = order.indexOf(dragId);
			var ai = order.indexOf(anchor);
			return di >= 0 && ai >= 0 && di === ai - 1;
		}
		if (appliedId === 'end') {
			return order[order.length - 1] === dragId;
		}
		return false;
	}

	async function run() {
		try {
			var mainBoard = document.getElementById('board-main');
			var linearList = document.getElementById('linear-list');

			var ws = GridDemo.createWorkspace({
				board: mainBoard,
				cards: GridDemo.MAIN_CARDS,
				group: 'grid-selftest',
				animation: 120,
				onEvent: function () { /* events exercised via order/session */ }
			});

			new Sortable(linearList, {
				animation: 0,
				forceFallback: true,
				fallbackOnBody: true,
				ghostClass: 'lin-ghost'
			});

			await wait(120);

			record('Sortable + GridMode attached', !!ws.sortable && !!ws.sortable._gridMode);
			record('seam marker element created on body', !!ws.sortable._gridMode.markerEl &&
				ws.sortable._gridMode.markerEl.parentNode === document.body);
			record('default linear list instantiated', !!Sortable.get(linearList));

			// ── Check 1: full grid drag follows the engine-committed seam ──
			var g1 = ws.getCardEl('g1');
			var start = await startDrag(g1);
			var session = liveSession(ws);
			record('grid session started for g1', !!session && session.dragId === 'g1', session && session.dragId);
			record('initial active seam is g1 slot (before:g2)', session && session.appliedId === 'before:g2',
				session ? session.appliedId : 'no session');

			session = liveSession(ws);
			var target = seamPoint(session, 'before:g8') ||
				seamPoint(session, 'before:g7') ||
				{ x: 400, y: 200 };
			var endPoint = await driveTo(target, start, 9, 90);
			session = liveSession(ws);
			var applied1 = session ? session.appliedId : null;
			record('engine switched away from the initial seam', applied1 !== 'before:g2', applied1);

			var marker = ws.sortable._gridMode.markerEl;
			record('marker gives placeholder feedback while dragging',
				marker.style.display !== 'none' && marker.style.left && marker.style.top,
				'marker display=' + marker.style.display);

			await endDragAt(endPoint[0], endPoint[1]);
			var order1 = ws.getOrder();
			record('dropped DOM order matches committed seam (' + applied1 + ')',
				orderSemanticsOk(order1, applied1, 'g1'), order1.join(','));
			record('Sortable active state cleared after drop', Sortable.active === null);

			// ── Check 2: RTL + width change refresh geometry mid-drag ─────
			var orderBefore2 = ws.getOrder().slice();
			var g3 = ws.getCardEl('g3');
			start = await startDrag(g3);
			session = liveSession(ws);
			var dirBefore = session.engine.snapshot.direction;
			record('initial direction is ltr', dirBefore === 'ltr', dirBefore);

			mainBoard.setAttribute('data-dir', 'rtl');
			mainBoard.setAttribute('data-width', 'narrow');
			await wait(260); // ResizeObserver + reflow + rAF refresh

			session = liveSession(ws);
			var dirAfter = session.engine.snapshot.direction;
			var colsAfter = getComputedStyle(mainBoard).gridTemplateColumns.split(' ').length;
			record('RTL switch refreshes measured direction', dirAfter === 'rtl', dirAfter);
			record('width preset changes grid track count to 3', colsAfter === 3, 'cols=' + colsAfter);

			var target2 = seamPoint(session, 'before:g10') || seamPoint(session, 'before:g9') ||
				{ x: 200, y: 200 };
			var endPoint2 = await driveTo(target2, start, 9, 90);
			session = liveSession(ws);
			var applied2 = session.appliedId;
			record('RTL grid still produces a committed seam', !!applied2 && applied2 !== 'before:g4', applied2);
			await endDragAt(endPoint2[0], endPoint2[1]);
			var order2 = ws.getOrder();
			record('RTL drop order matches target seam (' + applied2 + ')',
				orderSemanticsOk(order2, applied2, 'g3'), order2.join(','));

			// Restore LTR/standard so the cancel check has a stable baseline.
			mainBoard.setAttribute('data-dir', 'ltr');
			mainBoard.setAttribute('data-width', 'standard');
			await wait(200);

			// ── Check 3: Escape cancels and restores the pre-drag order ──
			var orderAtCancelStart = ws.getOrder().slice();
			var g1Now = ws.getCardEl('g1');
			start = await startDrag(g1Now);
			session = liveSession(ws);
			var target3 = seamPoint(session, 'before:g11') || seamPoint(session, 'before:g10') ||
				{ x: 500, y: 300 };
			await driveTo(target3, start, 8, 80);
			session = liveSession(ws);
			var movedDuringCancel = session.appliedId;
			record('cancel test actually reordered during drag', movedDuringCancel && movedDuringCancel !== 'before:g2',
				movedDuringCancel);

			document.dispatchEvent(new KeyboardEvent('keydown', {
				key: 'Escape', keyCode: 27, bubbles: true, cancelable: true
			}));
			await wait(280);

			var orderAfterCancel = ws.getOrder();
			record('Escape cancels and restores the exact prior order',
				JSON.stringify(orderAfterCancel) === JSON.stringify(orderAtCancelStart),
				'before=' + orderAtCancelStart.join(',') + ' | after=' + orderAfterCancel.join(','));
			record('grid session torn down after cancel', ws.sortable._gridMode.session === null);
			record('Sortable active cleared after cancel', Sortable.active === null);

			// ── Check 4: default linear list rules are preserved ─────────
			var linearItems = Array.prototype.slice.call(linearList.children);
			var l0 = linearItems[0].getBoundingClientRect();
			var l2 = linearItems[2].getBoundingClientRect();
			var linStart = { x: Math.round(l0.left + l0.width / 2), y: Math.round(l0.top + l0.height / 2) };
			var linTarget = { x: Math.round(l2.left + l2.width / 2), y: Math.round(l2.top + l2.height / 2) };
			await startDrag(linearItems[0]);
			// startDrag already pressed on the item; drive from its center.
			var linEnd = await driveTo(linTarget, linStart, 7, 80);
			await endDragAt(linEnd[0], linEnd[1]);
			var linOrder = Array.prototype.map.call(linearList.children, function (el) {
				return el.textContent.trim();
			}).join('|');
			record('default linear list still sorts down (upstream behaviour)',
				linOrder === 'Item 2|Item 3|Item 1|Item 4|Item 5', linOrder);

			renderResults();
		} catch (err) {
			record('selftest runner threw: ' + (err && err.message ? err.message : err), false,
				err && err.stack ? String(err.stack).split('\n').slice(0, 3).join(' <- ') : '');
			renderResults();
		}
	}

	if (document.readyState === 'loading') {
		document.addEventListener('DOMContentLoaded', run);
	} else {
		run();
	}
})();
