/*
 * iziToast modal layer stack — real-DOM interaction tests (jsdom).
 *
 * Run:  node test/modal-stack.cjs
 *
 * These tests drive the ACTUAL built artifact (dist/js/iziToast.js) through
 * real DOM events: element.click(), dispatched KeyboardEvents for Tab /
 * Escape and MouseEvents for backdrop clicks, with real focus moves. They
 * prove (not merely assert CSS z-index):
 *
 *   1. A modal confirm owns mask / Escape / backdrop-click / focus restore
 *      while a business dialog sits underneath; closing the iziToast layer
 *      restores the background dialog and its focus.
 *   2. Nested modal layers form a stack: closing the LOWER layer first never
 *      removes the TOP layer's mask; the top keeps keyboard/focus ownership.
 *   3. When the original focus node (or an intermediate anchor inside an
 *      already-removed lower layer) is gone, focus falls back to a connected
 *      focusable node instead of throwing or restoring a dead button.
 *   4. onClosed fires exactly once even when hide() is repeated during the
 *      exit animation, and the stack releases the layer after the animation.
 *   5. Tab / Shift+Tab cycle only inside the top modal's LIVE focusable
 *      list: disabled controls are skipped and buttons added after opening
 *      are included.
 *   6. Non-modal notifications keep rendering in parallel and are outside
 *      the modal focus scope.
 *   7. Button callbacks may open/close other toasts mid-callback.
 *   8. destroy() resets the stack and a later show installs fresh handlers.
 */

const fs = require('fs');
const path = require('path');
const assert = require('assert/strict');

const base = path.resolve(__dirname, '..');
const toolsDir = path.join(base, '.runtime-baseline-tools/node_modules');
const esbuild = require(path.join(toolsDir, 'esbuild'));
const { JSDOM } = require(path.join(toolsDir, 'jsdom'));

const ENTRY = process.env.IZI_ENTRY
	? path.resolve(base, process.env.IZI_ENTRY)
	: path.join(base, 'dist/js/iziToast.js');

// Bundle the UMD entry once; each scenario evaluates it in a fresh JSDOM.
const BUNDLED_CODE = esbuild.buildSync({
	entryPoints: [ENTRY],
	bundle: true,
	write: false,
	platform: 'node',
	format: 'cjs',
	nodePaths: [toolsDir],
	define: { 'process.env.NODE_ENV': '"test"' }
}).outputFiles[0].text;

const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));

async function waitFor(predicate, timeout = 4000, interval = 20, label) {
	const start = Date.now();
	let lastError;
	while (Date.now() - start < timeout) {
		try {
			const value = predicate();
			if (value) return value;
		} catch (err) {
			lastError = err;
		}
		await sleep(interval);
	}
	throw new Error('waitFor timed out' + (label ? ' for ' + label : '') + (lastError ? ': ' + lastError.message : ''));
}

/** Create an isolated jsdom environment and load a fresh iziToast instance. */
function createHarness(initialBody) {
	const dom = new JSDOM(
		'<!doctype html><html><head></head><body>' + (initialBody || '') + '</body></html>',
		{ url: 'https://example.test/app/', pretendToBeVisual: true, runScripts: 'outside-only' }
	);
	const w = dom.window;
	for (const key of ['window', 'document', 'HTMLElement', 'Element', 'Node', 'MutationObserver', 'Event', 'KeyboardEvent', 'MouseEvent', 'CustomEvent', 'DOMParser', 'getComputedStyle', 'requestAnimationFrame', 'cancelAnimationFrame']) {
		global[key] = (typeof w[key] === 'function' && ['getComputedStyle', 'requestAnimationFrame', 'cancelAnimationFrame'].includes(key))
			? w[key].bind(w)
			: w[key];
	}
	Object.defineProperty(global, 'navigator', { configurable: true, value: w.navigator });
	global.matchMedia = w.matchMedia = q => ({ matches: false, media: q, addListener() {}, removeListener() {}, addEventListener() {}, removeEventListener() {} });

	const mod = { exports: {} };
	new Function('require', 'module', 'exports', BUNDLED_CODE)(require, mod, mod.exports);
	const izi = mod.exports.default || mod.exports;

	return {
		dom,
		window: w,
		document: w.document,
		izi,
		close() { try { dom.window.close(); } catch (e) { /* noop */ } }
	};
}

function windowOf(node) {
	// Document nodes have no ownerDocument; their defaultView is the window.
	return (node && node.nodeType === 9) ? node.defaultView : node.ownerDocument.defaultView;
}
function dispatch(el, eventType, CtorName, init) {
	const win = windowOf(el);
	const ev = new win[CtorName](eventType, Object.assign({ bubbles: true, cancelable: true }, init || {}));
	el.dispatchEvent(ev);
	return ev;
}
function click(el) {
	return dispatch(el, 'click', 'MouseEvent', { view: windowOf(el) });
}
function pressKey(el, eventType, init) {
	return dispatch(el, eventType || 'keydown', 'KeyboardEvent', Object.assign({ key: '', keyCode: 0, which: 0 }, init || {}));
}
function tabOn(el, shift) {
	return pressKey(el || document.activeElement, 'keydown', { key: 'Tab', code: 'Tab', keyCode: 9, which: 9, shiftKey: !!shift });
}
function escapeOn(el, eventType) {
	return pressKey(el || document, eventType || 'keydown', { key: 'Escape', code: 'Escape', keyCode: 27, which: 27 });
}
function overlayClick(doc) {
	const ov = doc.querySelector('.iziToast-overlay');
	assert.ok(ov, 'an iziToast overlay should exist');
	click(ov);
	return ov;
}

/**
 * Build a realistic "business dialog" lower layer: its own mask, dialog and
 * controls, plus its own Escape/backdrop handlers that yield while an
 * iziToast modal stack is on top (the stack discipline a well-behaved lower
 * layer follows).
 */
function buildBusinessDialog(doc) {
	const mask = doc.createElement('div');
	mask.id = 'biz-mask';
	mask.setAttribute('data-test', 'business-mask');
	mask.style.cssText = 'position:fixed;inset:0;background:rgba(0,0,0,.4);z-index:1000;';

	const dialog = doc.createElement('div');
	dialog.id = 'biz-dialog';
	dialog.setAttribute('role', 'dialog');
	dialog.setAttribute('aria-modal', 'true');
	dialog.style.cssText = 'position:fixed;top:40px;left:40px;z-index:1001;background:#fff;padding:16px;';

	const trigger = doc.createElement('button');
	trigger.type = 'button';
	trigger.id = 'biz-trigger';
	trigger.textContent = 'Open confirm';

	const ok = doc.createElement('button');
	ok.type = 'button';
	ok.id = 'biz-ok';
	ok.textContent = 'Business OK';

	const cancel = doc.createElement('button');
	cancel.type = 'button';
	cancel.id = 'biz-cancel';
	cancel.textContent = 'Business cancel';

	dialog.appendChild(trigger);
	dialog.appendChild(ok);
	dialog.appendChild(cancel);
	doc.body.appendChild(mask);
	doc.body.appendChild(dialog);

	const state = { closed: false, maskClicks: 0, escapes: 0 };
	mask.addEventListener('click', () => {
		// The business backdrop only regains control once no iziToast modal is up.
		if (doc.querySelector('.iziToast-overlay')) return;
		state.maskClicks++;
		state.closed = true;
		mask.style.display = 'none';
		dialog.style.display = 'none';
	});
	doc.addEventListener('keydown', e => {
		if ((e.key === 'Escape' || e.keyCode === 27) && !doc.querySelector('.iziToast-overlay')) {
			state.escapes++;
			state.closed = true;
			mask.style.display = 'none';
			dialog.style.display = 'none';
		}
	});

	return { mask, dialog, trigger, ok, cancel, state };
}

function deferred() {
	let resolve, reject;
	const promise = new Promise((res, rej) => { resolve = res; reject = rej; });
	return { promise, resolve, reject };
}

// ---------------------------------------------------------------------------
// Test runner
// ---------------------------------------------------------------------------
const results = [];
async function test(name, fn) {
	const started = Date.now();
	const checks = [];
	const check = (label, cond, detail) => {
		checks.push({ label, pass: !!cond, detail: detail === undefined ? null : String(detail) });
		if (!cond) throw new assert.AssertionError({ message: 'CHECK FAILED: ' + label + (detail !== undefined ? ' — ' + detail : '') });
	};
	const t = {
		check,
		async expectClose(closedPromise, label) {
			await Promise.race([
				closedPromise,
				sleep(5000).then(() => { throw new Error('timed out waiting for onClosed (' + label + ')'); })
			]);
		}
	};
	try {
		await fn(t);
		results.push({ name, status: 'passed', ms: Date.now() - started, checks });
		console.log('PASS  ' + name + '  (' + (Date.now() - started) + 'ms, ' + checks.length + ' checks)');
	} catch (err) {
		results.push({ name, status: 'failed', ms: Date.now() - started, checks, error: err && (err.stack || err.message) || String(err) });
		console.log('FAIL  ' + name + '  — ' + (err && err.message ? err.message : err));
		const failedCheck = checks.find(c => !c.pass);
		if (failedCheck) console.log('      failed check: ' + failedCheck.label + (failedCheck.detail ? ' | ' + failedCheck.detail : ''));
	}
}

// ---------------------------------------------------------------------------
// Scenario 1: backdrop restoration + focus return to the business trigger
// ---------------------------------------------------------------------------
async function runScenarios() {
await test('S1 背景恢复: modal confirm owns mask/click/Esc/focus and restores business dialog', async ({ check }) => {
	const h = createHarness();
	const { document: doc, izi } = h;
	try {
		const biz = buildBusinessDialog(doc);

		let closedCount = 0;
		const closed = deferred();
		// A closing-event counter proves the close lifecycle runs once.
		let closingEvents = 0;
		doc.addEventListener('iziToast-closing', () => { closingEvents++; });

		// The business dialog's trigger opens the iziToast confirm from a
		// real click handler (the production integration shape).
		biz.trigger.addEventListener('click', function () {
			izi.question({
				id: 's1-confirm',
				overlay: true,
				overlayClose: true,
				closeOnEscape: true,
				timeout: false,
				drag: false,
				close: false,
				transitionIn: '',
				transitionOut: '',
				position: 'center',
				title: 'Delete record?',
				message: 'This confirm is layered above the business dialog.',
				overlayColor: 'rgba(0,0,0,0.55)',
				buttons: [
					['Confirm', function (instance, settings, elements) {
						instance.hide(settings, elements.toast, 'button');
					}, true],
					['Cancel', function (instance, settings, elements) {
						instance.hide(settings, elements.toast, 'cancel');
					}]
				],
				onClosed: function () { closedCount++; closed.resolve(); }
			});
		});

		biz.trigger.focus();
		check('business trigger starts focused', doc.activeElement === biz.trigger, doc.activeElement.id);
		click(biz.trigger); // real DOM click -> business handler opens the confirm

		const toast = await waitFor(() => doc.getElementById('s1-confirm'), 2000, 10, 's1 toast');
		const ov = await waitFor(() => doc.querySelector('.iziToast-overlay'), 2000, 10, 's1 overlay');
		check('exactly one stack overlay exists', doc.querySelectorAll('.iziToast-overlay').length === 1);
		check('overlay carries stack marker', ov.hasAttribute('data-iziToast-stack'));
		check('overlay uses top layer color', ov.style.background === 'rgba(0, 0, 0, 0.55)' || ov.style.background === 'rgba(0,0,0,0.55)', ov.style.background);

		// Focus moves into the modal (the focus-flagged Confirm button).
		await waitFor(() => toast.contains(doc.activeElement), 800, 15, 'focus inside modal');
		await sleep(350); // let the library's focus:true timeout settle
		check('focus landed on Confirm button', doc.activeElement && doc.activeElement.textContent === 'Confirm', doc.activeElement && doc.activeElement.textContent);

		// Business layer is still in the DOM and its mask untouched.
		check('business dialog still present while modal open', !!doc.getElementById('biz-dialog'));
		check('business mask still present', biz.mask.isConnected);

		// Real backdrop click on the iziToast mask closes ONLY this top layer.
		click(ov);
		await closed.promise;
		await waitFor(() => !doc.getElementById('s1-confirm'), 3000, 20, 's1 toast removed');
		await waitFor(() => !doc.querySelector('.iziToast-overlay'), 3000, 20, 's1 overlay removed');

		check('onClosed fired exactly once', closedCount === 1, 'count=' + closedCount);
		check('iziToast-closing dispatched exactly once', closingEvents === 1, 'events=' + closingEvents);
		check('stack depth released to 0', izi.modalStack.depth() === 0, 'depth=' + izi.modalStack.depth());
		check('children record released', Object.keys(izi.children).length === 0, Object.keys(izi.children).join(','));

		// Focus is restored to the original business trigger.
		check('focus restored to business trigger', doc.activeElement === biz.trigger,
			'active=' + (doc.activeElement && (doc.activeElement.id || doc.activeElement.tagName)));

		// The background layer has regained responsibility: clicking the
		// business mask now closes the business dialog (background restored).
		click(biz.mask);
		check('business backdrop click works again after izi closes', biz.state.maskClicks === 1 && biz.state.closed === true);
		check('business dialog hidden by its own handler', biz.dialog.style.display === 'none');

		// Escape on the (now topmost) business layer works.
		biz.dialog.style.display = '';
		biz.state.closed = false;
		pressKey(doc, 'keydown', { key: 'Escape', keyCode: 27 });
		check('business Escape works after stack drained', biz.state.escapes === 1);
	} finally {
		h.close();
	}
});

// ---------------------------------------------------------------------------
// Scenario 2: nested close order — lower first keeps top mask; final focus
// falls back through the removed lower anchor to the business trigger.
// ---------------------------------------------------------------------------
await test('S2 嵌套关闭顺序: 先关下层不移走顶层遮罩; 顶层退出焦点回退到存活锚点', async ({ check }) => {
	const h = createHarness();
	const { document: doc, izi } = h;
	try {
		const biz = buildBusinessDialog(doc);
		biz.trigger.focus();

		const closedA = deferred();
		const closedB = deferred();
		let countA = 0, countB = 0;
		let closingA = 0;
		doc.addEventListener('iziToast-closing', e => {
			if (e.detail && e.detail.id === 'nested-a') closingA++;
		});

		izi.show({
			id: 'nested-a',
			overlay: true, overlayClose: true, closeOnEscape: true,
			timeout: false, drag: false, close: false,
			transitionIn: '', transitionOut: '', position: 'center',
			title: 'Layer A', message: 'Lower confirm',
			buttons: [
				['Open B', function (instance, settings, elements) {
					// Opening the next layer from a button callback.
					izi.show({
						id: 'nested-b',
						overlay: true, overlayClose: true, closeOnEscape: true,
						timeout: false, drag: false, close: false,
						transitionIn: '', transitionOut: '', position: 'center',
						title: 'Layer B', message: 'Top confirm',
						buttons: [
							['B OK', function (i2, s2, els2) { i2.hide(s2, els2.toast, 'button'); }]
						],
						onClosed: function () { countB++; closedB.resolve(); }
					});
				}, true],
				['Close A', function (instance, settings, elements) {
					instance.hide(settings, elements.toast, 'lower-button');
				}]
			],
			onClosed: function () { countA++; closedA.resolve(); }
		});

		const toastA = await waitFor(() => doc.getElementById('nested-a'), 2000, 10, 'A');
		const btnOpenB = await waitFor(() => toastA.querySelector('.iziToast-buttons button'), 1000, 10, 'Open B button');
		await sleep(350); // focus:true on Open B settles
		check('stack depth is 1 after A', izi.modalStack.depth() === 1, 'depth=' + izi.modalStack.depth());

		// Real click on A's "Open B" opens the nested top layer.
		btnOpenB.focus();
		click(btnOpenB);

		const toastB = await waitFor(() => doc.getElementById('nested-b'), 2000, 10, 'B');
		await waitFor(() => izi.modalStack.depth() === 2, 1000, 10, 'depth 2');
		await sleep(100);

		const overlayBeforeLowerClose = doc.querySelector('.iziToast-overlay');
		check('one shared mask for the whole stack', doc.querySelectorAll('.iziToast-overlay').length === 1);
		check('top layer is B', izi.modalStack.top() && izi.modalStack.top().settings.id === 'nested-b');
		check('focus inside top B after open', toastB.contains(doc.activeElement),
			'active=' + (doc.activeElement && doc.activeElement.textContent));

		// --- Close the LOWER layer A first (via its own button, real event).
		const btnCloseA = Array.from(toastA.querySelectorAll('.iziToast-buttons button'))
			.find(b => b.textContent === 'Close A');
		check('found Close A button', !!btnCloseA);
		click(btnCloseA);

		// Repeated hide calls during A's animation must be idempotent.
		izi.hide({}, toastA, 'duplicate-1');
		izi.hide({}, toastA, 'duplicate-2');
		click(btnCloseA); // the close button is still in the DOM during animation

		await closedA.promise;
		await waitFor(() => !doc.getElementById('nested-a'), 3000, 20, 'A removed');

		check('A onClosed exactly once despite repeated hide', countA === 1, 'countA=' + countA);
		check('A closing event exactly once', closingA === 1, 'closingA=' + closingA);

		// THE key nesting invariant: the top layer's mask was not moved/removed.
		check('top mask element is the SAME element after lower close',
			overlayBeforeLowerClose.isConnected && doc.querySelector('.iziToast-overlay') === overlayBeforeLowerClose);
		check('top overlay still present', !!doc.querySelector('.iziToast-overlay'));
		check('top toast B still alive', !!doc.getElementById('nested-b'));
		check('stack depth is 1 with B on top', izi.modalStack.depth() === 1 && izi.modalStack.top().settings.id === 'nested-b');
		check('focus handed to surviving top B', toastB.contains(doc.activeElement),
			'active=' + (doc.activeElement && (doc.activeElement.textContent || doc.activeElement.id)));

		// --- Close the TOP layer B with a real Escape key event.
		pressKey(toastB, 'keydown', { key: 'Escape', keyCode: 27 });
		await closedB.promise;
		await waitFor(() => !doc.getElementById('nested-b'), 3000, 20, 'B removed');
		await waitFor(() => !doc.querySelector('.iziToast-overlay'), 3000, 20, 'B overlay removed');

		check('B onClosed exactly once', countB === 1, 'countB=' + countB);
		check('stack fully released', izi.modalStack.depth() === 0);

		// B's saved anchor was A's "Open B" button, which was removed with A.
		// The stack must walk the focus trail back to the live business trigger.
		check('focus did not return to removed A button',
			!(doc.activeElement && !doc.activeElement.isConnected));
		check('focus fell back to live business trigger', doc.activeElement === biz.trigger,
			'active=' + (doc.activeElement && (doc.activeElement.id || doc.activeElement.textContent || doc.activeElement.tagName)));
		check('business dialog still visible in background', biz.dialog.isConnected && biz.dialog.style.display !== 'none');
	} finally {
		h.close();
	}
});

// ---------------------------------------------------------------------------
// Scenario 3: original focus node deleted -> safe fallback to a connected node
// ---------------------------------------------------------------------------
await test('S3 焦点退路: 原触发按钮被删除后关闭弹层不抛错且焦点落在存活元素', async ({ check }) => {
	const h = createHarness();
	const { document: doc, izi } = h;
	try {
		// A persistent background control that remains after the launcher is gone.
		const safety = doc.createElement('button');
		safety.type = 'button';
		safety.id = 'safety-button';
		safety.textContent = 'Safety';
		doc.body.appendChild(safety);

		const launcher = doc.createElement('button');
		launcher.type = 'button';
		launcher.id = 'launcher';
		launcher.textContent = 'Launch';
		doc.body.appendChild(launcher);

		launcher.focus();
		check('launcher focused initially', doc.activeElement === launcher);

		const closed = deferred();
		let closedCount = 0;
		launcher.click();
		izi.question({
			id: 's3-modal',
			overlay: true, overlayClose: true, closeOnEscape: true,
			timeout: false, drag: false, close: false,
			transitionIn: '', transitionOut: '', position: 'center',
			message: 'The launcher will be deleted while this is open.',
			buttons: [['OK', (instance, settings, elements) => instance.hide(settings, elements.toast, 'button'), true]],
			onClosed: () => { closedCount++; closed.resolve(); }
		});

		const modal = await waitFor(() => doc.getElementById('s3-modal'), 2000, 10, 's3 modal');
		await waitFor(() => modal.contains(doc.activeElement), 800, 15, 'focus in s3');

		// Simulate the business page re-rendering and removing the original node.
		launcher.remove();
		check('original focus node removed from DOM', !launcher.isConnected);

		// Close via backdrop click.
		overlayClick(doc);
		await closed.promise;
		await waitFor(() => !doc.getElementById('s3-modal'), 3000, 20, 's3 removed');
		await waitFor(() => !doc.querySelector('.iziToast-overlay'), 3000, 20, 's3 overlay removed');

		check('onClosed once', closedCount === 1);
		check('active element is connected after fallback', doc.activeElement && doc.activeElement.isConnected,
			'active=' + (doc.activeElement && (doc.activeElement.id || doc.activeElement.tagName)));
		check('focus did not go to the deleted launcher', doc.activeElement !== launcher);
		// Fallback chain reaches the first remaining focusable document control.
		check('focus landed on surviving safety button', doc.activeElement === safety,
			'active=' + (doc.activeElement && (doc.activeElement.id || doc.activeElement.tagName)));
	} finally {
		h.close();
	}
});

// ---------------------------------------------------------------------------
// Scenario 3b: no surviving background focusable -> body fallback, no throw
// ---------------------------------------------------------------------------
await test('S3b 焦点退路: 页面无其他可聚焦元素时安全回退到 body', async ({ check }) => {
	const h = createHarness();
	const { document: doc, izi } = h;
	try {
		const launcher = doc.createElement('button');
		launcher.id = 'only-launcher';
		launcher.textContent = 'Only launcher';
		doc.body.appendChild(launcher);
		launcher.focus();

		const closed = deferred();
		launcher.click();
		izi.show({
			id: 's3b-modal', overlay: true, overlayClose: true, timeout: false,
			drag: false, close: false, transitionIn: '', transitionOut: '', position: 'center',
			buttons: [['Close', (i, s, e) => i.hide(s, e.toast, 'button')]],
			onClosed: () => closed.resolve()
		});
		await waitFor(() => doc.getElementById('s3b-modal'), 2000, 10, 's3b modal');
		await waitFor(() => doc.getElementById('s3b-modal').contains(doc.activeElement), 800, 15, 'focus');

		launcher.remove();
		overlayClick(doc);
		await closed.promise;
		await waitFor(() => !doc.getElementById('s3b-modal'), 3000, 20, 's3b removed');
		await waitFor(() => !doc.querySelector('.iziToast-overlay'), 3000, 20, 's3b overlay removed');

		check('active element is body (safe fallback)', doc.activeElement === doc.body || doc.activeElement.tagName === 'BODY',
			'active=' + (doc.activeElement && doc.activeElement.tagName));
		check('stack empty', izi.modalStack.depth() === 0);
	} finally {
		h.close();
	}
});

// ---------------------------------------------------------------------------
// Scenario 4: Tab trap — disabled + dynamically added buttons, wrap both ways
// ---------------------------------------------------------------------------
await test('S4 Tab 陷阱: 循环限定在当前模态; 跳过禁用按钮; 纳入动态按钮; Shift+Tab 反向环绕', async ({ check }) => {
	const h = createHarness();
	const { document: doc, izi } = h;
	try {
		// A focusable control OUTSIDE the modal must never be reached by Tab.
		const outside = doc.createElement('button');
		outside.id = 'outside-button';
		outside.textContent = 'Outside';
		doc.body.appendChild(outside);

		izi.show({
			id: 's4-tab',
			overlay: true, closeOnEscape: false, timeout: false,
			drag: false, close: false, transitionIn: '', transitionOut: '', position: 'center',
			message: 'Tab cycling',
			buttons: [
				['One', function () {}],
				['Two', function () {}],
				['Three', function () {}]
			]
		});

		const modal = await waitFor(() => doc.getElementById('s4-tab'), 2000, 10, 's4 modal');
		const buttons = () => Array.from(modal.querySelectorAll('.iziToast-buttons button'));
		await waitFor(() => buttons().length === 3, 1000, 10, '3 buttons');

		// App state changes after open: disable "Two" and add a new button,
		// plus a dynamically added disabled button that must be skipped.
		const [one, two, three] = buttons();
		two.disabled = true;
		two.setAttribute('disabled', 'disabled');

		const dyn = doc.createElement('button');
		dyn.type = 'button';
		dyn.id = 'dyn-button';
		dyn.textContent = 'Dynamic';
		modal.querySelector('.iziToast-buttons').appendChild(dyn);

		const dynDisabled = doc.createElement('button');
		dynDisabled.type = 'button';
		dynDisabled.id = 'dyn-disabled';
		dynDisabled.textContent = 'Dynamic Disabled';
		dynDisabled.disabled = true;
		modal.querySelector('.iziToast-buttons').appendChild(dynDisabled);

		// Live focusable list (as the stack computes it on each Tab).
		const focusableIds = () => izi.modalStack.getFocusable().map(el => el.id ? '#' + el.id : el.textContent);
		const list = focusableIds();
		check('disabled Two excluded', !list.includes('Two'), JSON.stringify(list));
		check('dynamic enabled button included', list.includes('#dyn-button'), JSON.stringify(list));
		check('dynamic disabled button excluded', !list.includes('Dynamic Disabled'), JSON.stringify(list));
		check('outside button not in modal list', !list.includes('#outside-button') && !list.includes('Outside'));

		one.focus();
		check('start at One', doc.activeElement === one);

		const activeText = () => doc.activeElement && (doc.activeElement.textContent || doc.activeElement.id);
		const expectFocus = (expected, label) => {
			check(label + ' -> focus is ' + expected, activeText() === expected, 'actual=' + activeText());
			check(label + ' focus stays inside modal', modal.contains(doc.activeElement));
		};

		let ev = tabOn(one, false);
		check('Tab default prevented', ev.defaultPrevented === true);
		expectFocus('Three', 'Tab 1 skips disabled Two');

		tabOn(doc.activeElement, false);
		expectFocus('Dynamic', 'Tab 2 reaches dynamically added button');

		tabOn(doc.activeElement, false);
		expectFocus('One', 'Tab 3 wraps to first (One)');

		// Shift+Tab from the first wraps to the last ENABLED control (Dynamic).
		ev = tabOn(doc.activeElement, true);
		check('Shift+Tab default prevented', ev.defaultPrevented === true);
		expectFocus('Dynamic', 'Shift+Tab wraps backwards to last enabled');

		// Shift+Tab again walks backwards: Dynamic -> Three (Two disabled).
		tabOn(doc.activeElement, true);
		expectFocus('Three', 'Shift+Tab skips disabled Two backwards');

		// A focus attempt on a control outside the modal is captured and
		// redirected back into the top layer (defense in depth around Tab).
		outside.focus();
		check('focus guard redirects escaped focus into modal synchronously', modal.contains(doc.activeElement), 'active=' + activeText());
		await sleep(30);
		check('focus stays inside modal after guard', modal.contains(doc.activeElement), 'active=' + activeText());

		// Clean close.
		const closed = deferred();
		izi.hide({ onClosed: () => closed.resolve() }, modal, 'test-cleanup');
		await closed.promise;
		await waitFor(() => !doc.getElementById('s4-tab'), 3000, 20, 's4 removed');
	} finally {
		h.close();
	}
});

// ---------------------------------------------------------------------------
// Scenario 5: non-modal notifications render in parallel and stay out of the
// modal focus scope; closing the modal leaves the notification alive.
// ---------------------------------------------------------------------------
await test('S5 非模态通知并行显示且不进入模态 Tab 作用域', async ({ check }) => {
	const h = createHarness();
	const { document: doc, izi } = h;
	try {
		izi.show({
			id: 's5-modal', overlay: true, overlayClose: true, closeOnEscape: true,
			timeout: false, drag: false, close: false, transitionIn: '', transitionOut: '',
			position: 'center', message: 'Modal',
			buttons: [['Modal OK', (i, s, e) => i.hide(s, e.toast, 'button'), true]]
		});
		await waitFor(() => doc.getElementById('s5-modal'), 2000, 10, 's5 modal');
		await waitFor(() => izi.modalStack.depth() === 1, 1000, 10, 'depth');

		// A ordinary non-modal notification (no overlay) with its own button.
		izi.success({
			id: 's5-note', timeout: false, drag: false, transitionIn: '', transitionOut: '',
			position: 'bottomRight', title: 'Saved', message: 'Non-modal parallel notice',
			buttons: [['Note action', function () {}]]
		});
		const note = await waitFor(() => doc.getElementById('s5-note'), 2000, 10, 's5 note');
		await sleep(50);

		check('modal and non-modal toast coexist', !!doc.getElementById('s5-modal') && !!note);
		check('only the modal has an overlay', doc.querySelectorAll('.iziToast-overlay').length === 1);
		check('non-modal toast is not a stack layer', izi.modalStack.depth() === 1);

		const modal = doc.getElementById('s5-modal');
		await waitFor(() => modal.contains(doc.activeElement), 800, 15, 'modal focus');
		const modalFocusables = izi.modalStack.getFocusable().map(el => el.textContent);
		check('modal focus scope contains only modal button', modalFocusables.includes('Modal OK') && !modalFocusables.includes('Note action'),
			JSON.stringify(modalFocusables));

		// Tab cycles inside the modal only, never reaching the note button.
		const before = doc.activeElement;
		tabOn(before, false);
		check('Tab from modal stays within modal', modal.contains(doc.activeElement));
		check('Tab does not reach non-modal note button', doc.activeElement !== note.querySelector('button'));

		// Close the modal; the parallel notification must survive.
		const closed = deferred();
		modal.querySelector('.iziToast-buttons button').click();
		// The modal OK callback hides with the canonical settings; hook onClosed via stack? Use event:
		doc.addEventListener('iziToast-closed', function once(e) {
			if (e.detail && e.detail.id === 's5-modal') { doc.removeEventListener('iziToast-closed', once); closed.resolve(); }
		});
		await closed.promise;
		await waitFor(() => !doc.getElementById('s5-modal'), 3000, 20, 's5 modal removed');
		await waitFor(() => !doc.querySelector('.iziToast-overlay'), 3000, 20, 'overlay removed');

		check('non-modal notification survives modal close', !!doc.getElementById('s5-note'));
		check('stack empty after modal close', izi.modalStack.depth() === 0);

		// The non-modal notification can still be closed normally.
		const noteClosed = deferred();
		izi.hide({ onClosed: () => noteClosed.resolve() }, note, 'test');
		await noteClosed.promise;
		await waitFor(() => !doc.getElementById('s5-note'), 3000, 20, 'note removed');
	} finally {
		h.close();
	}
});

// ---------------------------------------------------------------------------
// Scenario 6: button callback opens another toast and closes the current one;
// repeated hide during animation keeps onClosed at one.
// ---------------------------------------------------------------------------
await test('S6 回调中打开/关闭其他 toast; 动画期重复 hide 不重复 onClosed 且资源释放', async ({ check }) => {
	const h = createHarness();
	const { document: doc, izi } = h;
	try {
		const pClosed = deferred();
		const qClosed = deferred();
		let pCount = 0, qCount = 0, pClosing = 0;
		doc.addEventListener('iziToast-closing', e => { if (e.detail && e.detail.id === 's6-p') pClosing++; });

		izi.show({
			id: 's6-p', overlay: true, overlayClose: false, timeout: false,
			drag: false, close: false, transitionIn: '', transitionOut: '', position: 'center',
			buttons: [['Chain', function (instance, settings, elements) {
				// Open Q first (so the stack is [P, Q]), then close P (lower).
				izi.show({
					id: 's6-q', overlay: true, overlayClose: true, closeOnEscape: true,
					timeout: false, drag: false, close: false, transitionIn: '', transitionOut: '',
					position: 'center', message: 'Q',
					buttons: [['Q OK', (i, s, e) => i.hide(s, e.toast, 'button')]],
					onClosed: () => { qCount++; qClosed.resolve(); }
				});
				instance.hide(settings, elements.toast, 'chain-close');
			}]] ,
			onClosed: () => { pCount++; pClosed.resolve(); }
		});

		const p = await waitFor(() => doc.getElementById('s6-p'), 2000, 10, 'P');
		await waitFor(() => p.querySelector('.iziToast-buttons button'), 1000, 10, 'P button');
		p.querySelector('.iziToast-buttons button').click();

		const q = await waitFor(() => doc.getElementById('s6-q'), 2000, 10, 'Q');
		await waitFor(() => izi.modalStack.depth() === 2, 1000, 10, 'depth 2');
		const ov = doc.querySelector('.iziToast-overlay');

		// Hammer hide on P while its animation runs (the Chain callback's
		// own hide already started the close; further calls must be no-ops).
		izi.hide({}, p, 'repeat-1');
		izi.hide({}, p, 'repeat-2');
		izi.hide({}, p, 'repeat-3');

		await pClosed.promise;
		await waitFor(() => !doc.getElementById('s6-p'), 3000, 20, 'P removed');
		check('P onClosed once', pCount === 1, 'pCount=' + pCount);
		check('P closing event once', pClosing === 1, 'pClosing=' + pClosing);
		check('Q and the shared mask survived P close', q.isConnected && ov.isConnected && doc.querySelector('.iziToast-overlay') === ov);
		check('stack top is Q', izi.modalStack.top().settings.id === 's6-q');

		// Close Q via backdrop click (top-only delegation).
		click(ov);
		await qClosed.promise;
		await waitFor(() => !doc.getElementById('s6-q'), 3000, 20, 'Q removed');
		await waitFor(() => !doc.querySelector('.iziToast-overlay'), 3000, 20, 'Q overlay removed');
		check('Q onClosed once', qCount === 1, 'qCount=' + qCount);
		check('stack drained and children released', izi.modalStack.depth() === 0 && Object.keys(izi.children).length === 0);
	} finally {
		h.close();
	}
});

// ---------------------------------------------------------------------------
// Scenario 7: destroy() releases the stack; a later modal works with a single
// set of handlers (no duplicate Escape/Tab reactions).
// ---------------------------------------------------------------------------
await test('S7 destroy 释放栈与监听; 重建后 Tab/Escape 仍由唯一顶层负责', async ({ check }) => {
	const h = createHarness();
	const { document: doc, izi } = h;
	try {
		izi.show({ id: 's7-a', overlay: true, closeOnEscape: true, timeout: false, drag: false, close: false, transitionIn: '', transitionOut: '' });
		izi.show({ id: 's7-b', overlay: true, closeOnEscape: true, timeout: false, drag: false, close: false, transitionIn: '', transitionOut: '' });
		await waitFor(() => izi.modalStack.depth() === 2, 1000, 10, 'depth 2');
		check('two layers registered', doc.querySelectorAll('.iziToast').length === 2);

		izi.destroy();
		check('destroy removes overlays', doc.querySelectorAll('.iziToast-overlay').length === 0);
		check('destroy removes toasts', doc.querySelectorAll('.iziToast').length === 0);
		check('stack reset', izi.modalStack.depth() === 0);
		check('children reset', Object.keys(izi.children).length === 0);

		// Re-open after destroy: fresh stack, handlers re-installed once.
		izi.show({
			id: 's7-c', overlay: true, closeOnEscape: true, timeout: false, drag: false,
			close: false, transitionIn: '', transitionOut: '', position: 'center',
			buttons: [['C One', function () {}], ['C Two', function () {}]]
		});
		const c = await waitFor(() => doc.getElementById('s7-c'), 2000, 10, 'C');
		const btns = () => Array.from(c.querySelectorAll('.iziToast-buttons button'));
		await waitFor(() => btns().length === 2, 1000, 10, 'C buttons');
		btns()[0].focus();

		tabOn(btns()[0], false);
		check('Tab after destroy cycles within new modal', doc.activeElement === btns()[1], doc.activeElement.textContent);
		tabOn(doc.activeElement, false);
		check('Tab wraps to first after destroy', doc.activeElement === btns()[0], doc.activeElement.textContent);

		// One Escape closes the single top layer exactly once.
		let closed = 0;
		doc.addEventListener('iziToast-closed', e => { if (e.detail && e.detail.id === 's7-c') closed++; });
		escapeOn(doc, 'keydown');
		await waitFor(() => !doc.getElementById('s7-c'), 3000, 20, 'C removed');
		await sleep(200);
		check('Escape closed rebuilt modal (closed event once)', closed === 1, 'closed=' + closed);
		check('stack drained after Escape', izi.modalStack.depth() === 0);
	} finally {
		h.close();
	}
});

// ---------------------------------------------------------------------------
// Scenario 8: modal with no tabbable controls anchors focus on the container;
// Tab cannot escape; backdrop close restores the launcher.
// ---------------------------------------------------------------------------
await test('S8 无控件模态: 焦点锚定容器且 Tab 不外逃; 背景关闭后恢复触发按钮', async ({ check }) => {
	const h = createHarness();
	const { document: doc, izi } = h;
	try {
		const launcher = doc.createElement('button');
		launcher.id = 's8-launch';
		launcher.type = 'button';
		launcher.textContent = 'Launch';
		doc.body.appendChild(launcher);
		launcher.focus();

		const closed = deferred();
		izi.show({
			id: 's8-modal', overlay: true, overlayClose: true, closeOnEscape: true,
			timeout: false, drag: false, close: false,
			transitionIn: '', transitionOut: '', position: 'center',
			message: 'A modal with no buttons or inputs',
			onClosed: () => closed.resolve()
		});

		const modal = await waitFor(() => doc.getElementById('s8-modal'), 2000, 10, 's8 modal');
		await waitFor(() => modal.contains(doc.activeElement), 800, 15, 'focus anchored');
		check('focus anchored inside modal container', modal.contains(doc.activeElement),
			'active=' + (doc.activeElement && (doc.activeElement.id || doc.activeElement.tagName)));
		check('modal container has tabindex=-1 focus anchor', modal.getAttribute('tabindex') === '-1');
		check('live focusable list is empty', izi.modalStack.getFocusable().length === 0);

		const ev = tabOn(doc.activeElement, false);
		check('Tab is prevented when there are no controls', ev.defaultPrevented === true);
		check('focus remains inside modal after Tab', modal.contains(doc.activeElement));

		overlayClick(doc);
		await closed.promise;
		await waitFor(() => !doc.getElementById('s8-modal'), 3000, 20, 's8 removed');
		await waitFor(() => !doc.querySelector('.iziToast-overlay'), 3000, 20, 's8 overlay removed');
		check('focus restored to launcher', doc.activeElement === launcher,
			'active=' + (doc.activeElement && (doc.activeElement.id || doc.activeElement.tagName)));
		check('stack empty', izi.modalStack.depth() === 0);
	} finally {
		h.close();
	}
});
}

// ---------------------------------------------------------------------------
// Report
// ---------------------------------------------------------------------------
(async () => {
	await runScenarios();
	const passed = results.filter(r => r.status === 'passed').length;
	const failed = results.length - passed;
	const evidence = {
		suite: 'iziToast modal-stack real-DOM tests',
		entry: path.relative(base, ENTRY),
		generatedAt: new Date().toISOString(),
		total: results.length,
		passed,
		failed,
		results
	};
	fs.writeFileSync(path.join(base, 'modal-stack.evidence.json'), JSON.stringify(evidence, null, 2) + '\n');
	console.log('\n' + '='.repeat(72));
	console.log(`Modal stack tests: ${passed}/${results.length} scenarios passed`);
	const checkTotal = results.reduce((n, r) => n + (r.checks ? r.checks.length : 0), 0);
	const checkFailed = results.reduce((n, r) => n + (r.checks ? r.checks.filter(c => !c.pass).length : 0), 0);
	console.log(`Checks recorded: ${checkTotal - checkFailed}/${checkTotal} passed`);
	console.log('Evidence written to modal-stack.evidence.json');
	process.exit(failed ? 1 : 0);
})().catch(err => {
	console.error('Runner crashed:', err);
	process.exit(2);
});
