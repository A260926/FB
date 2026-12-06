import { h, Fragment, render } from 'preact';
import { useLocation } from '../src/router.js';
import { LocationProvider, Router, Route } from '../src/router.js';
import lazy from '../src/lazy.js';
import { isUsableFocusTarget, readEntryId } from '../src/focus-restoration.js';
import * as chai from 'chai';
import * as sinon from 'sinon';
import sinonChai from 'sinon-chai';

import './setup.js';

const expect = chai.expect;
chai.use(sinonChai);

/**
 * Timing helpers. Navigations flush through Preact's scheduler and the focus
 * coordinator's microtask, so a short macrotask wait is enough for the
 * synchronous cases; the lazy cases are driven by the manually released
 * deferreds below.
 */
const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));
const flush = () => sleep(2);

/** A Promise whose settlement is controlled by the test. */
function deferred() {
	let resolve, reject;
	const promise = new Promise((res, rej) => {
		resolve = res;
		reject = rej;
	});
	return { promise, resolve, reject };
}

const downloadHref =
	typeof URL.createObjectURL === 'function'
		? URL.createObjectURL(new Blob(['Hello Focus'], { type: 'text/plain' }))
		: '/focus-test-download.txt';

/* ------------------------------------------------------------------ */
/* Test pages                                                          */
/* ------------------------------------------------------------------ */

const HomePage = () => (
	<section className="page home" data-page="home">
		<h1>Home</h1>
		<label>
			Home search
			<input data-iso-focus-key="home-search" data-iso-focus-default type="text" aria-label="Home search" />
		</label>
		<button type="button" data-iso-focus-key="home-action">Home action</button>
		<nav>
			<a href="/a">Go to A</a>
			<a href="/b">Go to B</a>
			<a href="#home-section" id="home-fragment">Fragment link</a>
			<a href={downloadHref} download="focus-restoration.txt" id="home-download">
				Download link
			</a>
		</nav>
		<section id="home-section">
			<h2>Home section</h2>
		</section>
	</section>
);

const PageA = () => (
	<section className="page page-a" data-page="a">
		<h1>A</h1>
		<input data-iso-focus-key="a-one" data-iso-focus-default type="text" aria-label="A one" />
		<button type="button" data-iso-focus-key="a-two">A two</button>
		<button type="button" data-iso-focus-key="a-three">A three</button>
		<nav>
			<a href="/b">Go to B</a>
			<a href="/">Back Home</a>
		</nav>
	</section>
);

const PageB = () => (
	<section className="page page-b" data-page="b">
		<h1>B</h1>
		<input data-iso-focus-key="b-one" data-iso-focus-default type="text" aria-label="B one" />
		<button type="button" data-iso-focus-key="b-two">B two</button>
		<nav>
			<a href="/a">Go to A</a>
			<a href="/">Back Home</a>
		</nav>
	</section>
);

const FastPage = () => (
	<section className="page fast" data-page="fast">
		<h1>Fast</h1>
		<input data-iso-focus-key="fast-input" data-iso-focus-default type="text" aria-label="Fast input" />
	</section>
);

const OtherPage = () => (
	<section className="page other" data-page="other">
		<h1>Other</h1>
		<input data-iso-focus-key="other-input" data-iso-focus-default type="text" aria-label="Other input" />
	</section>
);

const ReplaceTargetPage = () => (
	<section className="page replaced" data-page="replaced">
		<h1>Replaced</h1>
		<input data-iso-focus-key="replaced-one" data-iso-focus-default type="text" aria-label="Replaced one" />
		<button type="button" data-iso-focus-key="replaced-two">Replaced two</button>
	</section>
);

/** Page whose remembered keyed control can be hidden by a test flag. */
let hideFallbackKey = false;
const FallbackPage = () => (
	<section className="page fallback" data-page="fallback">
		<h1>Fallback</h1>
		<input
			data-iso-focus-key="fallback-key"
			type="text"
			aria-label="Fallback key"
			style={hideFallbackKey ? { display: 'none' } : undefined}
		/>
		<input data-iso-focus-key="fallback-default" data-iso-focus-default type="text" aria-label="Fallback default" />
	</section>
);

/** Page whose declared default landing is itself unusable (disabled). */
const DeadDefaultPage = () => (
	<section className="page dead-default" data-page="dead-default">
		<h1>Dead default</h1>
		<input data-iso-focus-default type="text" aria-label="Disabled default" disabled />
		<button type="button" data-iso-focus-key="dead-other">Usable other control</button>
	</section>
);

const LinksOnlyPage = () => (
	<section className="page links-only" data-page="links-only">
		<h1>Links</h1>
		<input data-iso-focus-key="links-default" data-iso-focus-default type="text" aria-label="Links default" />
		<a href="#links-section" id="links-fragment">
			Fragment link
		</a>
		<a href={downloadHref} download="focus-restoration.txt" id="links-download">
			Download link
		</a>
		<section id="links-section">
			<h2>Links section</h2>
		</section>
	</section>
);

/* ------------------------------------------------------------------ */
/* Harness                                                             */
/* ------------------------------------------------------------------ */

describe('focus restoration', () => {
	let scratch;
	let loc;
	let focusSpy;
	let pushSpy;
	let replaceSpy;

	const LocationProbe = () => {
		loc = useLocation();
		return null;
	};

	beforeEach(() => {
		scratch = document.createElement('div');
		scratch.className = 'focus-test-scratch';
		document.body.appendChild(scratch);
		history.replaceState(null, null, '/');
		hideFallbackKey = false;
		focusSpy = sinon.spy(HTMLElement.prototype, 'focus');
		pushSpy = sinon.spy(history, 'pushState');
		replaceSpy = sinon.spy(history, 'replaceState');
	});

	afterEach(() => {
		focusSpy.restore();
		pushSpy.restore();
		replaceSpy.restore();
		render(null, scratch);
		scratch.remove();
		loc = undefined;
	});

	const keyEl = key => scratch.querySelector(`[data-iso-focus-key="${key}"]`);
	const defaultEl = () => scratch.querySelector('[data-iso-focus-default]');
	const focusedKey = () => {
		const active = document.activeElement;
		return active && active.nodeType === 1 ? active.getAttribute('data-iso-focus-key') : null;
	};
	const focusCallsFor = el => focusSpy.getCalls().filter(call => call.thisValue === el);

	function renderApp(jsx) {
		render(jsx, scratch);
	}

	const syncApp = (providerProps = {}) => (
		<LocationProvider focusRestoration {...providerProps}>
			<Router>
				<HomePage path="/" />
				<PageA path="/a" />
				<PageB path="/b" />
				<FastPage path="/fast" />
				<OtherPage path="/other" />
				<ReplaceTargetPage path="/replaced" />
				<FallbackPage path="/fallback" />
				<DeadDefaultPage path="/dead" />
				<LinksOnlyPage path="/links" />
			</Router>
			<LocationProbe />
		</LocationProvider>
	);

	it('keeps the original behavior when focusRestoration is not enabled', async () => {
		renderApp(
			<LocationProvider>
				<Router>
					<HomePage path="/" />
					<PageB path="/b" />
				</Router>
				<LocationProbe />
			</LocationProvider>
		);
		await sleep(5);

		expect(scratch.querySelector('[data-page="home"]')).to.exist;
		focusSpy.resetHistory();

		loc.route('/b');
		await sleep(5);

		expect(scratch.querySelector('[data-page="b"]')).to.exist;
		// Without the opt-in the router never calls focus on the page default.
		expect(focusSpy.getCalls()).to.have.length(0);
		expect(focusedKey()).to.equal(null);
	});

	it('does not move focus on the first mount', async () => {
		renderApp(syncApp());
		await sleep(5);

		expect(scratch.querySelector('[data-page="home"]')).to.exist;
		expect(focusSpy.getCalls()).to.have.length(0);
		expect(document.activeElement).to.equal(document.body);
	});

	it('moves focus to the page default after a synchronous route and uses preventScroll', async () => {
		renderApp(syncApp());
		await sleep(5);
		focusSpy.resetHistory();

		loc.route('/b');
		await sleep(5);

		expect(scratch.querySelector('[data-page="b"]')).to.exist;
		const target = keyEl('b-one');
		expect(document.activeElement).to.equal(target);
		expect(focusedKey()).to.equal('b-one');

		const calls = focusCallsFor(target);
		expect(calls).to.have.length(1);
		expect(calls[0].args[0]).to.deep.equal({ preventScroll: true });
	});

	it('restores the last focused control per history entry across A -> B -> A and back/forward', async () => {
		renderApp(syncApp());
		await sleep(5);

		// Entry 0: Home at "/" — keyboard user focuses the first search field.
		keyEl('home-search').focus();
		await flush();
		expect(focusedKey()).to.equal('home-search');

		// Entry 1: A (first visit) -> default a-one, then user picks a-two.
		scratch.querySelector('a[href="/a"]').click();
		await sleep(5);
		expect(loc).to.deep.include({ url: '/a' });
		expect(scratch.querySelector('[data-page="a"]')).to.exist;
		expect(focusedKey()).to.equal('a-one');
		keyEl('a-two').focus();
		await flush();

		// Entry 2: B (first visit) -> default b-one, then b-two.
		scratch.querySelector('[data-page="a"] a[href="/b"]').click();
		await sleep(5);
		expect(scratch.querySelector('[data-page="b"]')).to.exist;
		expect(focusedKey()).to.equal('b-one');
		keyEl('b-two').focus();
		await flush();

		// Entry 3: A again via push — same URL as entry 1 but a NEW history
		// entry, so it must land on its default rather than A1's a-two.
		scratch.querySelector('[data-page="b"] a[href="/a"]').click();
		await sleep(5);
		expect(loc).to.deep.include({ url: '/a' });
		expect(focusedKey()).to.equal('a-one');
		// The second A visit remembers a different control than the first.
		keyEl('a-three').focus();
		await flush();

		// Entry 4: B again (new entry) with its own remembered control.
		scratch.querySelector('[data-page="a"] a[href="/b"]').click();
		await sleep(5);
		expect(focusedKey()).to.equal('b-one');
		keyEl('b-two').focus();
		await flush();

		// Back to the second A entry: restores a-three.
		history.back();
		await sleep(10);
		expect(loc.url).to.equal('/a');
		expect(scratch.querySelector('[data-page="a"]')).to.exist;
		expect(focusedKey()).to.equal('a-three');

		// Back to the first B entry: restores b-two.
		history.back();
		await sleep(10);
		expect(loc.url).to.equal('/b');
		expect(focusedKey()).to.equal('b-two');

		// Back to the first A entry: restores a-two (its own record, not the
		// second A visit's a-three).
		history.back();
		await sleep(10);
		expect(loc.url).to.equal('/a');
		expect(focusedKey()).to.equal('a-two');

		// Forward replays the per-entry memories.
		history.forward();
		await sleep(10);
		expect(loc.url).to.equal('/b');
		expect(focusedKey()).to.equal('b-two');

		history.forward();
		await sleep(10);
		expect(loc.url).to.equal('/a');
		expect(focusedKey()).to.equal('a-three');

		history.forward();
		await sleep(10);
		expect(loc.url).to.equal('/b');
		expect(focusedKey()).to.equal('b-two');
	});

	it('waits for a nested lazy leaf before focusing, then focuses exactly once', async () => {
		const childDeferred = deferred();
		let childFocusEvents = 0;

		const NestedChild = () => (
			<section className="leaf nested-child" data-page="nested-child">
				<h1>Nested child</h1>
				<input
					data-iso-focus-key="child-input"
					data-iso-focus-default
					type="text"
					aria-label="Nested child input"
					onFocus={() => {
						childFocusEvents++;
					}}
				/>
			</section>
		);
		const LazyChild = lazy(() => childDeferred.promise.then(() => NestedChild));

		const Layout = () => (
			<div className="layout" data-layout>
				<header>
					<span>App layout</span>
					<input data-iso-focus-key="layout-search" type="text" aria-label="Layout search" />
				</header>
				<main>
					<Router>
						<Route path="/child" component={LazyChild} />
					</Router>
				</main>
			</div>
		);

		const mountNestedApp = () =>
			(
				<LocationProvider focusRestoration>
					<Router>
						<HomePage path="/" />
						<Route path="/app/*" component={Layout} />
					</Router>
					<LocationProbe />
				</LocationProvider>
			);
		renderApp(mountNestedApp());
		await sleep(5);

		loc.route('/app/child');
		await sleep(5);

		// The parent layout is already displayed while the lazy leaf waits.
		expect(scratch.querySelector('[data-layout]')).to.exist;
		expect(scratch.textContent).to.include('App layout');
		// The leaf is not rendered yet and focus must not have been moved to it.
		expect(keyEl('child-input')).to.equal(null);
		expect(
			focusSpy
				.getCalls()
				.filter(call => call.thisValue && typeof call.thisValue.hasAttribute === 'function' && call.thisValue.hasAttribute('data-iso-focus-default'))
		).to.have.length(0);

		// Release the manually controlled lazy load.
		childDeferred.resolve();
		await sleep(10);

		expect(scratch.querySelector('[data-page="nested-child"]')).to.exist;
		const child = keyEl('child-input');
		expect(document.activeElement).to.equal(child);
		expect(focusedKey()).to.equal('child-input');
		expect(childFocusEvents).to.equal(1);
		const childCalls = focusCallsFor(child);
		expect(childCalls).to.have.length(1);
		expect(childCalls[0].args[0]).to.deep.equal({ preventScroll: true });

		// A repeated render of the same tree must not focus a second time.
		renderApp(mountNestedApp());
		await sleep(5);
		expect(childFocusEvents).to.equal(1);
		expect(focusCallsFor(child)).to.have.length(1);
	});

	it('keeps the old page operable while loading and cancels focus when navigating again', async () => {
		const slowDeferred = deferred();

		const SlowPage = () => (
			<section className="page slow" data-page="slow">
				<h1>Slow page</h1>
				<input data-iso-focus-key="slow-input" data-iso-focus-default type="text" aria-label="Slow input" />
			</section>
		);
		const SlowPageLazy = lazy(() => slowDeferred.promise.then(() => SlowPage));

		renderApp(
			<LocationProvider focusRestoration>
				<Router>
					<HomePage path="/" />
					<SlowPageLazy path="/slow" />
					<FastPage path="/fast" />
				</Router>
				<LocationProbe />
			</LocationProvider>
		);
		await sleep(5);

		keyEl('home-search').focus();
		await flush();

		loc.route('/slow');
		await sleep(5);

		// The lazy route is pending: the previous Home page stays mounted and
		// the user's focus remains on its control (no premature body focus).
		expect(scratch.querySelector('[data-page="home"]')).to.exist;
		expect(keyEl('slow-input')).to.equal(null);
		expect(focusedKey()).to.equal('home-search');

		// Navigate again before the slow load resolves, this time to a sync page.
		loc.route('/fast');
		await sleep(5);

		expect(scratch.querySelector('[data-page="fast"]')).to.exist;
		expect(scratch.querySelector('[data-page="home"]')).to.equal(null);
		expect(focusedKey()).to.equal('fast-input');

		// The stale slow navigation completes later: it must not perform the
		// deferred focus move (and its page must never replace Fast).
		slowDeferred.resolve();
		await sleep(10);
		await sleep(10);

		expect(scratch.querySelector('[data-page="slow"]')).to.equal(null);
		expect(scratch.querySelector('[data-page="fast"]')).to.exist;
		expect(focusedKey()).to.equal('fast-input');
		expect(keyEl('slow-input')).to.equal(null);
	});

	it('yields automatic focus when the user actively moves focus while waiting', async () => {
		const lazyDeferred = deferred();
		let lazyDefaultFocusEvents = 0;

		const InterruptLazyPage = () => (
			<section className="page interrupt-lazy" data-page="interrupt-lazy">
				<h1>Interrupt lazy</h1>
				<input
					data-iso-focus-key="interrupt-lazy-default"
					data-iso-focus-default
					type="text"
					aria-label="Interrupt lazy default"
					onFocus={() => {
						lazyDefaultFocusEvents++;
					}}
				/>
			</section>
		);
		const InterruptLazy = lazy(() => lazyDeferred.promise.then(() => InterruptLazyPage));

		renderApp(
			<LocationProvider focusRestoration>
				<Router>
					<HomePage path="/" />
					<InterruptLazy path="/lazy" />
				</Router>
				<LocationProbe />
			</LocationProvider>
		);
		await sleep(5);

		keyEl('home-search').focus();
		await flush();

		loc.route('/lazy');
		await sleep(5);
		expect(scratch.querySelector('[data-page="home"]')).to.exist;

		// While the lazy page is waiting, the user tabs/clicks another control
		// on the still-operable old page.
		keyEl('home-action').focus();
		await flush();
		expect(focusedKey()).to.equal('home-action');

		// The load finishes and the new page is displayed...
		lazyDeferred.resolve();
		await sleep(10);

		expect(scratch.querySelector('[data-page="interrupt-lazy"]')).to.exist;
		// ...but the automatic restoration yielded to the user's focus and must
		// not be补做, including after additional flushes.
		expect(lazyDefaultFocusEvents).to.equal(0);
		expect(focusCallsFor(keyEl('interrupt-lazy-default'))).to.have.length(0);
		await sleep(10);
		expect(lazyDefaultFocusEvents).to.equal(0);
	});

	it('preserves history.state business fields and does not inherit replaced focus', async () => {
		// Existing application state must survive the router's state writes.
		history.replaceState({ businessField: 'keep-me', count: 7 }, '', '/');
		renderApp(syncApp());
		await sleep(5);

		const initialEntryId = readEntryId(history.state);
		expect(typeof initialEntryId).to.equal('string');
		expect(history.state).to.include({ businessField: 'keep-me', count: 7 });
		replaceSpy.resetHistory();
		pushSpy.resetHistory();

		// Focus a control on the Home entry, then replace the current entry.
		keyEl('home-search').focus();
		await flush();

		loc.route('/replaced', true);
		await sleep(5);

		expect(loc.url).to.equal('/replaced');
		expect(scratch.querySelector('[data-page="replaced"]')).to.exist;
		expect(replaceSpy).to.have.been.called;
		expect(pushSpy).not.to.have.been.called;

		// The merged state keeps every business field and carries the entry id.
		const lastReplaceState = replaceSpy.lastCall.args[0];
		expect(lastReplaceState).to.include({ businessField: 'keep-me', count: 7 });
		expect(readEntryId(lastReplaceState)).to.be.a('string');

		// A replace is a fresh visit: it lands on the replaced page's default
		// instead of inheriting Home's remembered control.
		expect(focusedKey()).to.equal('replaced-one');

		// The replaced entry still records its own control for later traversal.
		keyEl('replaced-two').focus();
		await flush();

		loc.route('/fast');
		await sleep(5);
		expect(focusedKey()).to.equal('fast-input');

		history.back();
		await sleep(10);
		expect(loc.url).to.equal('/replaced');
		expect(scratch.querySelector('[data-page="replaced"]')).to.exist;
		expect(focusedKey()).to.equal('replaced-two');
	});

	it('uses the page default when a remembered key is hidden on return', async () => {
		renderApp(syncApp());
		await sleep(5);

		loc.route('/fallback');
		await sleep(5);
		expect(focusedKey()).to.equal('fallback-default');

		// The keyboard user focuses the keyed control on this entry.
		keyEl('fallback-key').focus();
		await flush();
		expect(focusedKey()).to.equal('fallback-key');

		// Move to another entry...
		loc.route('/other');
		await sleep(5);
		expect(focusedKey()).to.equal('other-input');

		// ...and while away, the remembered control becomes hidden on the page.
		hideFallbackKey = true;
		history.back();
		await sleep(10);

		expect(loc.url).to.equal('/fallback');
		expect(scratch.querySelector('[data-page="fallback"]')).to.exist;
		const remembered = keyEl('fallback-key');
		expect(getComputedStyle(remembered).display).to.equal('none');
		// The unavailable key falls back to the usable page default.
		expect(document.activeElement).to.equal(keyEl('fallback-default'));
		expect(focusedKey()).to.equal('fallback-default');
	});

	it('leaves focus in place when neither the key nor the default is usable', async () => {
		renderApp(syncApp());
		await sleep(5);
		focusSpy.resetHistory();

		loc.route('/dead');
		await sleep(5);

		expect(scratch.querySelector('[data-page="dead-default"]')).to.exist;
		const deadDefault = defaultEl();
		expect(deadDefault.disabled).to.equal(true);
		// The disabled default cannot be focused; the coordinator must not move
		// focus anywhere else just to have a landing.
		expect(focusCallsFor(deadDefault)).to.have.length(0);
		expect(document.activeElement).to.equal(document.body);
	});

	it('does not trigger automatic focus for fragment links or router-ignored links', async () => {
		renderApp(
			<LocationProvider focusRestoration>
				<Router>
					<LinksOnlyPage path="/links" />
				</Router>
				<LocationProbe />
			</LocationProvider>
		);
		// Start at "/" but render the links page directly via the route by
		// replacing the location through the router for a deterministic mount.
		loc.route('/links');
		await sleep(5);
		expect(scratch.querySelector('[data-page="links-only"]')).to.exist;

		defaultEl().focus();
		await flush();
		focusSpy.resetHistory();
		const theDefault = defaultEl();

		// Same-page fragment: the router declines it and the location context
		// does not change, so no automatic focus move is scheduled.
		scratch.querySelector('#links-fragment').click();
		await sleep(5);
		expect(location.hash).to.equal('#links-section');
		expect(loc.url).to.equal('/links');
		expect(focusCallsFor(theDefault)).to.have.length(0);

		// Download links are also not taken over by the router.
		scratch.querySelector('#links-download').click();
		await sleep(5);
		expect(loc.url).to.equal('/links');
		expect(focusCallsFor(theDefault)).to.have.length(0);
	});

	it('never performs a deferred focus move after the Provider unmounts', async () => {
		const unmountDeferred = deferred();
		const UnmountLazyPage = () => (
			<section data-page="unmount-lazy">
				<h1>Unmount lazy</h1>
				<input data-iso-focus-key="unmount-lazy-key" data-iso-focus-default type="text" />
			</section>
		);
		const UnmountLazy = lazy(() => unmountDeferred.promise.then(() => UnmountLazyPage));

		renderApp(
			<LocationProvider focusRestoration>
				<Router>
					<HomePage path="/" />
					<UnmountLazy path="/unmount-lazy" />
				</Router>
				<LocationProbe />
			</LocationProvider>
		);
		await sleep(5);

		loc.route('/unmount-lazy');
		await sleep(5);
		expect(keyEl('unmount-lazy-key')).to.equal(null);

		// Tear the Provider (and its controller) down while the load is pending.
		render(null, scratch);
		scratch.remove();

		// The old navigation completes afterwards; nothing may refocus.
		unmountDeferred.resolve();
		await sleep(10);
		await sleep(10);

		expect(focusSpy.getCalls().some(call => call.thisValue && call.thisValue.hasAttribute?.('data-iso-focus-key'))).to.equal(false);
	});

	it('validates focus targets against removal, hiding, disabled and inert regions', () => {
		const container = document.createElement('div');
		document.body.appendChild(container);

		const attached = document.createElement('input');
		container.appendChild(attached);
		expect(isUsableFocusTarget(attached)).to.equal(true);

		const removed = document.createElement('input');
		expect(isUsableFocusTarget(removed)).to.equal(false);

		const hidden = document.createElement('input');
		hidden.hidden = true;
		container.appendChild(hidden);
		expect(isUsableFocusTarget(hidden)).to.equal(false);

		const cssHidden = document.createElement('input');
		cssHidden.style.display = 'none';
		container.appendChild(cssHidden);
		expect(isUsableFocusTarget(cssHidden)).to.equal(false);

		const disabled = document.createElement('button');
		disabled.disabled = true;
		container.appendChild(disabled);
		expect(isUsableFocusTarget(disabled)).to.equal(false);

		const inertRegion = document.createElement('div');
		inertRegion.setAttribute('inert', '');
		const inertInput = document.createElement('input');
		inertRegion.appendChild(inertInput);
		container.appendChild(inertRegion);
		expect(isUsableFocusTarget(inertInput)).to.equal(false);

		container.remove();
	});
});
