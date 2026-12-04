import { h, render } from 'preact';
import * as chai from 'chai';

import { LocationProvider, Router, useLocation } from '../src/router.js';
import lazy, { ErrorBoundary } from '../src/lazy.js';

import './setup.js';

const expect = chai.expect;

/** Flush timers / Preact and microtask scheduling. */
const tick = (ms = 0) => new Promise(resolve => setTimeout(resolve, ms));

/**
 * Poll until `check()` returns a truthy value. Drives all asynchronous
 * commits (Preact flushes, lazy promises, history traversal) without relying
 * on fixed sleeps.
 */
async function waitFor(check, { timeout = 4000, interval = 10, message = 'condition was not reached' } = {}) {
	const started = Date.now();
	let lastError;
	while (Date.now() - started < timeout) {
		try {
			const value = check();
			if (value) return value;
		} catch (err) {
			lastError = err;
		}
		await tick(interval);
	}
	throw new Error(`${message} (timed out after ${timeout}ms)${lastError ? `: ${lastError.message}` : ''}`);
}

/** A promise whose resolution is controlled by the test. */
function deferred() {
	let resolve, reject;
	const promise = new Promise((res, rej) => {
		resolve = res;
		reject = rej;
	});
	return { promise, resolve, reject };
}

/** Track explicit `element.focus()` calls (the restoration uses preventScroll). */
function installFocusSpy() {
	const calls = [];
	const original = HTMLElement.prototype.focus;
	HTMLElement.prototype.focus = function focusSpy(options) {
		calls.push({ element: this, preventScroll: !!(options && options.preventScroll) });
		return original.call(this, options);
	};
	return {
		calls,
		restore() {
			HTMLElement.prototype.focus = original;
		}
	};
}

/** Count `focus` events on an element for negative assertions. */
function countFocusEvents(element) {
	let count = 0;
	const handler = () => {
		count++;
	};
	element.addEventListener('focus', handler);
	return {
		get count() {
			return count;
		},
		dispose() {
			element.removeEventListener('focus', handler);
		}
	};
}

let loc;
const LocationProbe = () => {
	loc = useLocation();
	return null;
};

describe('focus restoration', () => {
	let scratch;

	beforeEach(() => {
		if (scratch) {
			render(null, scratch);
			scratch.remove();
		}
		loc = undefined;
		scratch = document.createElement('scratch');
		document.body.appendChild(scratch);
		history.replaceState(null, null, '/');
	});

	afterEach(() => {
		if (scratch) {
			render(null, scratch);
			scratch.remove();
			scratch = null;
		}
	});

	describe('opt-in and synchronous pages', () => {
		it('keeps the default behavior when focusRestoration is not enabled', async function () {
			this.timeout(15000);
			let defaultB;
			const A = () => (
				<section data-page="a">
					<button data-iso-focus-default="">A default</button>
					<button data-iso-focus-key="a-one">A one</button>
				</section>
			);
			const B = () => (
				<section data-page="b">
					<button data-iso-focus-default="" ref={el => (defaultB = el)}>B default</button>
					<button data-iso-focus-key="b-one">B one</button>
				</section>
			);

			render(
				<LocationProvider>
					<Router>
						<A path="/" />
						<B path="/b" />
					</Router>
					<LocationProbe />
				</LocationProvider>,
				scratch
			);
			await waitFor(() => scratch.querySelector('[data-page="a"]'));
			await tick(10);
			expect(document.activeElement).to.equal(document.body);

			loc.route('/b');
			await waitFor(() => scratch.querySelector('[data-page="b"]'));
			await tick(20);

			// No opt-in: the router must not move focus on its own.
			expect(defaultB).to.not.equal(null);
			expect(document.activeElement).to.equal(document.body);
		});

		it('does not move focus on first mount even when a default marker exists', async function () {
			this.timeout(15000);
			let defaultA;
			const A = () => (
				<section data-page="a">
					<button data-iso-focus-default="" ref={el => (defaultA = el)}>A default</button>
					<button data-iso-focus-key="a-one">A one</button>
				</section>
			);

			render(
				<LocationProvider focusRestoration>
					<Router>
						<A path="/" />
					</Router>
					<LocationProbe />
				</LocationProvider>,
				scratch
			);

			await waitFor(() => defaultA);
			await tick(20);
			expect(document.activeElement).to.equal(document.body);
		});

		it('focuses the leaf default after a synchronous route() navigation, without scrolling', async function () {
			this.timeout(15000);
			let defaultB;
			const spy = installFocusSpy();
			try {
				const A = () => (
					<section data-page="a">
						<button data-iso-focus-default="">A default</button>
					</section>
				);
				const B = () => (
					<section data-page="b">
						<button data-iso-focus-default="" ref={el => (defaultB = el)}>B default</button>
					</section>
				);

				render(
					<LocationProvider focusRestoration>
						<Router>
							<A path="/" />
							<B path="/b" />
						</Router>
						<LocationProbe />
					</LocationProvider>,
					scratch
				);
				await waitFor(() => scratch.querySelector('[data-page="a"]'));
				await tick(10);

				loc.route('/b');
				await waitFor(() => document.activeElement === defaultB);
				await tick(10);

				expect(document.activeElement).to.equal(defaultB);
				const moves = spy.calls.filter(c => c.element === defaultB);
				expect(moves).to.have.length(1);
				expect(moves[0].preventScroll).to.equal(true);
			} finally {
				spy.restore();
			}
		});

		it('focuses the new leaf default after clicking an intercepted in-site link', async function () {
			this.timeout(15000);
			let defaultB;
			const A = () => (
				<section data-page="a">
					<a href="/b">Go to B</a>
					<button data-iso-focus-default="">A default</button>
				</section>
			);
			const B = () => (
				<section data-page="b">
					<button data-iso-focus-default="" ref={el => (defaultB = el)}>B default</button>
				</section>
			);

			render(
				<LocationProvider focusRestoration>
					<Router>
						<A path="/" />
						<B path="/b" />
					</Router>
					<LocationProbe />
				</LocationProvider>,
				scratch
			);
			await waitFor(() => scratch.querySelector('a[href="/b"]'));
			await tick(10);

			scratch.querySelector('a[href="/b"]').click();
			await waitFor(() => document.activeElement === defaultB);

			expect(loc.url).to.equal('/b');
			expect(document.activeElement).to.equal(defaultB);
		});

		it('does not trigger auto focus for same-page fragment links or links the router ignores', async function () {
			this.timeout(15000);
			let defaultA;
			const A = () => (
				<section data-page="a">
					<a href="#section-two">Same-page fragment</a>
					<a
						href="/ignored"
						onClick={e => e.preventDefault()}
					>
						Out-of-scope-ish link
					</a>
					<div id="section-two">
						<button data-iso-focus-key="fragment-target">Fragment target</button>
					</div>
					<button data-iso-focus-default="" ref={el => (defaultA = el)}>A default</button>
				</section>
			);

			render(
				<LocationProvider focusRestoration scope="/app">
					<Router>
						<A path="/" />
						<Ignored path="/ignored" />
					</Router>
					<LocationProbe />
				</LocationProvider>,
				scratch
			);
			await waitFor(() => defaultA);
			await tick(10);
			const defaultFocus = countFocusEvents(defaultA);

			// Same-page fragment link: the router leaves it entirely alone.
			scratch.querySelector('a[href="#section-two"]').click();
			await tick(30);
			expect(loc.url).to.equal('/');
			expect(defaultFocus.count).to.equal(0);
			expect(document.activeElement).to.not.equal(defaultA);

			// Modifier-clicked internal link is ignored by the interceptor.
			const modifierLink = scratch.querySelector('a[href="/ignored"]');
			modifierLink.dispatchEvent(
				new MouseEvent('click', { bubbles: true, cancelable: true, ctrlKey: true })
			);
			await tick(30);
			expect(loc.url).to.equal('/');
			expect(defaultFocus.count).to.equal(0);

			// A plain click on a link outside the provider scope is not taken over.
			modifierLink.setAttribute('href', '/outside-scope');
			modifierLink.click();
			await tick(30);
			expect(loc.url).to.equal('/');
			expect(defaultFocus.count).to.equal(0);
			defaultFocus.dispose();
		});
	});

	describe('per-history-entry memory', () => {
		it('remembers the focused control per history entry across back/forward and same-URL revisits', async function () {
			this.timeout(20000);
			const refs = {};
			const A = () => (
				<section data-page="a">
					<button data-iso-focus-default="" ref={el => (refs.aDefault = el)}>A default</button>
					<button data-iso-focus-key="a-one" ref={el => (refs.aOne = el)}>A one</button>
					<button data-iso-focus-key="a-two" ref={el => (refs.aTwo = el)}>A two</button>
				</section>
			);
			const B = () => (
				<section data-page="b">
					<button data-iso-focus-default="" ref={el => (refs.bDefault = el)}>B default</button>
					<button data-iso-focus-key="b-one" ref={el => (refs.bOne = el)}>B one</button>
					<button data-iso-focus-key="b-two" ref={el => (refs.bTwo = el)}>B two</button>
				</section>
			);

			render(
				<LocationProvider focusRestoration>
					<Router>
						<A path="/" />
						<B path="/b" />
					</Router>
					<LocationProbe />
				</LocationProvider>,
				scratch
			);
			await waitFor(() => refs.aDefault);
			await tick(10);
			expect(document.activeElement).to.equal(document.body);

			// First visit to "/" (history entry r0): keyboard user lands on / focuses A one.
			refs.aOne.focus();
			await tick(10);
			expect(document.activeElement).to.equal(refs.aOne);

			// A -> B (push, entry r1): first visit to B lands on B default.
			loc.route('/b');
			await waitFor(() => document.activeElement === refs.bDefault);

			// On B the user moves to B two.
			refs.bTwo.focus();
			await tick(10);
			expect(document.activeElement).to.equal(refs.bTwo);

			// Back to A's first entry (r0): restore A one.
			history.back();
			await waitFor(() => document.activeElement === refs.aOne);
			expect(scratch.querySelector('[data-page="a"]')).to.not.equal(null);

			// Forward to B (r1): restore B two.
			history.forward();
			await waitFor(() => document.activeElement === refs.bTwo);

			// Visit "/" again via push (entry r2) - same URL as r0 but a distinct
			// history record: the leaf default is used, not r0's remembered key.
			loc.route('/');
			await waitFor(() => document.activeElement === refs.aDefault);
			refs.aTwo.focus();
			await tick(10);
			expect(document.activeElement).to.equal(refs.aTwo);

			// Back to B (r1): B two.
			history.back();
			await waitFor(() => document.activeElement === refs.bTwo);

			// Back to the FIRST "/" visit (r0): A one - never A two despite the shared URL.
			history.back();
			await waitFor(() => document.activeElement === refs.aOne);

			// Forward through r1 (B two) to r2 (the second "/" visit): A two.
			history.forward();
			await waitFor(() => document.activeElement === refs.bTwo);
			history.forward();
			await waitFor(() => document.activeElement === refs.aTwo);
		});
	});

	describe('fallback resolution', () => {
		function mountFallbackApp(state) {
			const refs = {};
			history.replaceState(null, null, '/fallback');
			const Other = () => (
				<section data-page="other">
					<button data-iso-focus-default="" ref={el => (refs.otherDefault = el)}>Other default</button>
				</section>
			);
			const Fallback = () => (
				<section data-page="fallback">
					<button data-iso-focus-default="" ref={el => (refs.fbDefault = el)}>Fallback default</button>
					<button
						data-iso-focus-key="fb-key"
						disabled={state.disabled}
						hidden={state.hidden}
						ref={el => (refs.fbKey = el)}
					>
						Fallback key
					</button>
					<div inert={state.inert ? true : undefined}>
						<button data-iso-focus-key="fb-inert" ref={el => (refs.fbInert = el)}>Inert key</button>
					</div>
					{state.removed ? null : (
						<button data-iso-focus-key="fb-remove" ref={el => (refs.fbRemove = el)}>Remove key</button>
					)}
				</section>
			);

			render(
				<LocationProvider focusRestoration>
					<Router>
						<Fallback path="/fallback" />
						<Other path="/other" />
					</Router>
					<LocationProbe />
				</LocationProvider>,
				scratch
			);
			return refs;
		}

		async function leaveAndReturn(refs, mutate) {
			loc.route('/other');
			await waitFor(() => document.activeElement === refs.otherDefault);
			mutate();
			history.back();
			await waitFor(() => document.activeElement === refs.fbDefault);
			await tick(10);
		}

		it('uses the leaf default when the saved key control was removed', async function () {
			this.timeout(15000);
			const state = { removed: false, disabled: false, hidden: false, inert: false };
			const refs = mountFallbackApp(state);
			await waitFor(() => refs.fbDefault);
			await tick(10);

			refs.fbRemove.focus();
			await tick(10);
			expect(document.activeElement).to.equal(refs.fbRemove);

			await leaveAndReturn(refs, () => {
				state.removed = true;
			});

			expect(scratch.querySelector('[data-iso-focus-key="fb-remove"]')).to.equal(null);
			expect(document.activeElement).to.equal(refs.fbDefault);
		});

		it('uses the leaf default when the saved key control is disabled', async function () {
			this.timeout(15000);
			const state = { removed: false, disabled: false, hidden: false, inert: false };
			const refs = mountFallbackApp(state);
			await waitFor(() => refs.fbDefault);
			await tick(10);

			refs.fbKey.focus();
			await tick(10);
			expect(document.activeElement).to.equal(refs.fbKey);

			await leaveAndReturn(refs, () => {
				state.disabled = true;
			});

			const key = scratch.querySelector('[data-iso-focus-key="fb-key"]');
			expect(key.hasAttribute('disabled')).to.equal(true);
			expect(document.activeElement).to.equal(refs.fbDefault);
		});

		it('uses the leaf default when the saved key control is hidden', async function () {
			this.timeout(15000);
			const state = { removed: false, disabled: false, hidden: false, inert: false };
			const refs = mountFallbackApp(state);
			await waitFor(() => refs.fbDefault);
			await tick(10);

			refs.fbKey.focus();
			await tick(10);
			expect(document.activeElement).to.equal(refs.fbKey);

			await leaveAndReturn(refs, () => {
				state.hidden = true;
			});

			const key = scratch.querySelector('[data-iso-focus-key="fb-key"]');
			expect(key.hasAttribute('hidden')).to.equal(true);
			expect(document.activeElement).to.equal(refs.fbDefault);
		});

		it('uses the leaf default when the saved key control is inside an inert area', async function () {
			this.timeout(15000);
			const state = { removed: false, disabled: false, hidden: false, inert: false };
			const refs = mountFallbackApp(state);
			await waitFor(() => refs.fbDefault);
			await tick(10);

			refs.fbInert.focus();
			await tick(10);
			expect(document.activeElement).to.equal(refs.fbInert);

			await leaveAndReturn(refs, () => {
				state.inert = true;
			});

			const inertArea = scratch.querySelector('[inert]');
			expect(inertArea).to.not.equal(null);
			expect(document.activeElement).to.equal(refs.fbDefault);
		});

		it('keeps the current focus when neither the key nor a default is usable', async function () {
			this.timeout(15000);
			const state = { missing: false };
			const refs = {};
			const Nodef = () => (
				<section data-page="nodef">
					{state.missing ? null : (
						<button data-iso-focus-key="nd-key" ref={el => (refs.ndKey = el)}>No-default key</button>
					)}
				</section>
			);
			const Other = () => (
				<section data-page="other">
					<button data-iso-focus-default="" ref={el => (refs.otherDefault = el)}>Other default</button>
				</section>
			);

			history.replaceState(null, null, '/nodef');
			render(
				<LocationProvider focusRestoration>
					<Router>
						<Nodef path="/nodef" />
						<Other path="/other" />
					</Router>
					<LocationProbe />
				</LocationProvider>,
				scratch
			);
			await waitFor(() => refs.ndKey);
			await tick(10);
			refs.ndKey.focus();
			await tick(10);

			loc.route('/other');
			await waitFor(() => document.activeElement === refs.otherDefault);

			const spy = installFocusSpy();
			try {
				state.missing = true;
				history.back();
				await tick(50);

				expect(scratch.querySelector('[data-page="nodef"]')).to.not.equal(null);
				expect(scratch.querySelector('[data-iso-focus-key="nd-key"]')).to.equal(null);
				// No landing point: the controller must not call focus() at all.
				expect(spy.calls.filter(c => c.preventScroll)).to.have.length(0);
				expect(document.activeElement).to.equal(document.body);
			} finally {
				spy.restore();
			}
		});
	});

	describe('nested routes and lazy pages', () => {
		it('scopes restoration to the displayed leaf even when the parent layout has a same-keyed control', async function () {
			this.timeout(15000);
			const refs = {};
			const Leaf = () => (
				<section data-page="leaf">
					<button data-iso-focus-default="" ref={el => (refs.leafDefault = el)}>Leaf default</button>
					<button data-iso-focus-key="shared-key" ref={el => (refs.leafShared = el)}>Leaf shared key</button>
				</section>
			);
			const OtherLeaf = () => (
				<section data-page="other-leaf">
					<button data-iso-focus-default="" ref={el => (refs.otherLeafDefault = el)}>Other leaf default</button>
				</section>
			);
			const Layout = () => (
				<div data-page="layout">
					<header>
						<input
							data-iso-focus-key="shared-key"
							ref={el => (refs.layoutShared = el)}
							aria-label="Persistent layout search"
						/>
					</header>
					<Router>
						<Leaf path="/leaf" />
						<OtherLeaf path="/other" />
					</Router>
				</div>
			);

			history.replaceState(null, null, '/nest/leaf');
			render(
				<LocationProvider focusRestoration>
					<Router>
						<Layout path="/nest/*" />
					</Router>
					<LocationProbe />
				</LocationProvider>,
				scratch
			);
			await waitFor(() => refs.leafDefault);
			await tick(20);
			expect(document.activeElement).to.equal(document.body);

			// Focus the LEAF's copy of the shared key.
			refs.leafShared.focus();
			await tick(10);
			expect(document.activeElement).to.equal(refs.leafShared);

			loc.route('/nest/other');
			await waitFor(() => document.activeElement === refs.otherLeafDefault);

			history.back();
			await waitFor(() => document.activeElement === refs.leafShared);
			await tick(10);

			// The parent layout's same-keyed input must not be selected.
			expect(document.activeElement).to.equal(refs.leafShared);
			expect(document.activeElement).to.not.equal(refs.layoutShared);
		});

		it('waits for the whole nested lazy branch and moves focus exactly once', async function () {
			this.timeout(20000);
			const refs = {};
			const searchDeferred = deferred();
			let searchLoadStarted = false;

			const Trending = () => (
				<section data-page="trending">
					<button data-iso-focus-default="" ref={el => (refs.trendingDefault = el)}>Trending default</button>
					<button data-iso-focus-key="trending-item" ref={el => (refs.trendingItem = el)}>Trending item</button>
				</section>
			);
			const SearchPage = () => (
				<section data-page="search">
					<button data-iso-focus-default="" ref={el => (refs.searchDefault = el)}>Search default</button>
					<button data-iso-focus-key="search-item">Search item</button>
				</section>
			);
			const Search = lazy(() => {
				searchLoadStarted = true;
				return searchDeferred.promise.then(() => SearchPage);
			});
			const MoviesLayout = () => (
				<div data-page="movies-layout">
					<header>
						<input
							data-iso-focus-key="layout-search"
							ref={el => (refs.layoutSearch = el)}
							aria-label="Movies search"
						/>
					</header>
					<ErrorBoundary>
						<Router>
							<Trending path="/trending" />
							<Search path="/search" />
						</Router>
					</ErrorBoundary>
				</div>
			);

			history.replaceState(null, null, '/movies/trending');
			render(
				<LocationProvider focusRestoration>
					<Router>
						<MoviesLayout path="/movies/*" />
					</Router>
					<LocationProbe />
				</LocationProvider>,
				scratch
			);
			await waitFor(() => refs.trendingDefault);
			await tick(20);
			expect(document.activeElement).to.equal(document.body);

			// Keyboard user is on a control of the currently displayed leaf.
			refs.trendingItem.focus();
			await tick(10);
			expect(document.activeElement).to.equal(refs.trendingItem);

			const spy = installFocusSpy();
			try {
				loc.route('/movies/search');
				await waitFor(() => searchLoadStarted);

				// While the lazy child loads the old branch stays mounted and operable;
				// the controller must not yank focus to body or the not-yet-existing page.
				expect(scratch.querySelector('[data-page="trending"]')).to.not.equal(null);
				expect(scratch.querySelector('[data-page="search"]')).to.equal(null);
				expect(document.activeElement).to.equal(refs.trendingItem);
				await tick(20);
				expect(spy.calls.filter(c => c.preventScroll)).to.have.length(0);

				searchDeferred.resolve();
				await waitFor(() => scratch.querySelector('[data-page="search"]'));
				await waitFor(() => document.activeElement === refs.searchDefault);
				await tick(30);

				expect(document.activeElement).to.equal(refs.searchDefault);
				const searchMoves = spy.calls.filter(c => c.element === refs.searchDefault);
				expect(searchMoves).to.have.length(1);
				expect(searchMoves[0].preventScroll).to.equal(true);
			} finally {
				spy.restore();
			}
		});

		it('yields the automatic move when the user focuses another control while the lazy page loads', async function () {
			this.timeout(20000);
			const refs = {};
			const searchDeferred = deferred();
			let searchLoadStarted = false;

			const Trending = () => (
				<section data-page="trending">
					<button data-iso-focus-default="" ref={el => (refs.trendingDefault = el)}>Trending default</button>
				</section>
			);
			const SearchPage = () => (
				<section data-page="search">
					<button data-iso-focus-default="" ref={el => (refs.searchDefault = el)}>Search default</button>
				</section>
			);
			const Search = lazy(() => {
				searchLoadStarted = true;
				return searchDeferred.promise.then(() => SearchPage);
			});
			const MoviesLayout = () => (
				<div data-page="movies-layout">
					<header>
						<input
							data-iso-focus-key="layout-search"
							ref={el => (refs.layoutSearch = el)}
							aria-label="Movies search"
						/>
					</header>
					<Router>
						<Trending path="/trending" />
						<Search path="/search" />
					</Router>
				</div>
			);

			history.replaceState(null, null, '/movies/trending');
			render(
				<LocationProvider focusRestoration>
					<Router>
						<MoviesLayout path="/movies/*" />
					</Router>
					<LocationProbe />
				</LocationProvider>,
				scratch
			);
			await waitFor(() => refs.trendingDefault);
			await tick(20);

			loc.route('/movies/search');
			await waitFor(() => searchLoadStarted);
			await tick(10);

			// The user actively moves focus to the persistent layout control.
			refs.layoutSearch.focus();
			await tick(20);
			expect(document.activeElement).to.equal(refs.layoutSearch);

			searchDeferred.resolve();
			await waitFor(() => scratch.querySelector('[data-page="search"]'));
			await tick(40);

			// The ready page must not steal focus; the user's choice stands.
			expect(refs.searchDefault).to.not.equal(null);
			expect(document.activeElement).to.equal(refs.layoutSearch);
			expect(document.activeElement).to.not.equal(refs.searchDefault);
		});
	});

	describe('navigation races and lifecycle', () => {
		it('supersedes an in-flight lazy navigation and ignores its late completion', async function () {
			this.timeout(20000);
			const bDeferred = deferred();
			let bLoadStarted = false;
			let cDefault;

			const A = () => (
				<section data-page="a">
					<button data-iso-focus-default="">A default</button>
				</section>
			);
			const BPage = () => (
				<section data-page="b">
					<button data-iso-focus-default="">B default</button>
				</section>
			);
			const B = lazy(() => {
				bLoadStarted = true;
				return bDeferred.promise.then(() => BPage);
			});
			const C = () => (
				<section data-page="c">
					<button data-iso-focus-default="" ref={el => (cDefault = el)}>C default</button>
				</section>
			);

			render(
				<LocationProvider focusRestoration>
					<ErrorBoundary>
						<Router>
							<A path="/" />
							<B path="/b" />
							<C path="/c" />
						</Router>
					</ErrorBoundary>
					<LocationProbe />
				</LocationProvider>,
				scratch
			);
			await waitFor(() => scratch.querySelector('[data-page="a"]'));
			await tick(10);

			// Start loading B (manual promise keeps it pending).
			loc.route('/b');
			await waitFor(() => bLoadStarted);
			expect(scratch.querySelector('[data-page="a"]')).to.not.equal(null);

			// Navigate again while B is still loading: C is synchronous and ready now.
			loc.route('/c');
			await waitFor(() => document.activeElement === cDefault);
			expect(scratch.querySelector('[data-page="c"]')).to.not.equal(null);
			expect(document.activeElement).to.equal(cDefault);

			// B finishes late: it must not commit and must not trigger a focus move.
			bDeferred.resolve();
			await tick(50);

			expect(scratch.querySelector('[data-page="c"]')).to.not.equal(null);
			expect(scratch.querySelector('[data-page="b"]')).to.equal(null);
			expect(document.activeElement).to.equal(cDefault);
		});

		it('cancels a pending focus move when the Provider unmounts', async function () {
			this.timeout(15000);
			const d = deferred();
			let loadStarted = false;
			const A = () => (
				<section data-page="a">
					<button data-iso-focus-default="">A default</button>
				</section>
			);
			const BPage = () => (
				<section data-page="b">
					<button data-iso-focus-default="">B default</button>
				</section>
			);
			const B = lazy(() => {
				loadStarted = true;
				return d.promise.then(() => BPage);
			});

			render(
				<LocationProvider focusRestoration>
					<Router>
						<A path="/" />
						<B path="/b" />
					</Router>
					<LocationProbe />
				</LocationProvider>,
				scratch
			);
			await waitFor(() => scratch.querySelector('[data-page="a"]'));
			await tick(10);

			loc.route('/b');
			await waitFor(() => loadStarted);

			const spy = installFocusSpy();
			try {
				// Unmount the whole provider tree while the lazy page is pending.
				render(null, scratch);
				await tick(10);

				// The old navigation completes afterwards; nothing may refocus.
				d.resolve();
				await tick(50);

				expect(spy.calls.filter(c => c.preventScroll)).to.have.length(0);
			} finally {
				spy.restore();
			}
		});
	});

	describe('replace and history.state', () => {
		it('preserves business fields in history.state and does not inherit the replaced page focus', async function () {
			this.timeout(15000);
			const refs = {};
			const A = () => (
				<section data-page="a">
					<button data-iso-focus-default="" ref={el => (refs.aDefault = el)}>A default</button>
					<button data-iso-focus-key="a-two" ref={el => (refs.aTwo = el)}>A two</button>
				</section>
			);
			const R = () => (
				<section data-page="r">
					<button data-iso-focus-default="" ref={el => (refs.rDefault = el)}>R default</button>
					<button data-iso-focus-key="r-key">R key</button>
				</section>
			);

			// Existing business state must survive the router's state handling.
			history.replaceState({ business: 'keep-me', count: 7 }, '', '/');
			const lengthBefore = history.length;

			render(
				<LocationProvider focusRestoration>
					<Router>
						<A path="/" />
						<R path="/r" />
					</Router>
					<LocationProbe />
				</LocationProvider>,
				scratch
			);
			await waitFor(() => refs.aTwo);
			await tick(10);

			// Mount annotation merges its token without dropping business fields.
			expect(history.state.business).to.equal('keep-me');
			expect(history.state.count).to.equal(7);
			expect(Object.prototype.hasOwnProperty.call(history.state, '__preactIsoFocusEntry')).to.equal(true);

			// Focus A two so the entry's remembered key is a-two.
			refs.aTwo.focus();
			await tick(10);
			expect(document.activeElement).to.equal(refs.aTwo);

			// replace(): no new history layer, fresh record for the replaced page.
			loc.route('/r', true);
			await waitFor(() => document.activeElement === refs.rDefault);
			await tick(10);

			expect(history.length).to.equal(lengthBefore);
			expect(history.state.business).to.equal('keep-me');
			expect(history.state.count).to.equal(7);
			expect(Object.prototype.hasOwnProperty.call(history.state, '__preactIsoFocusEntry')).to.equal(true);

			// The replaced page lands on its own default rather than inheriting a-two.
			expect(document.activeElement).to.equal(refs.rDefault);
			expect(document.activeElement).to.not.equal(refs.aTwo);
		});
	});
});

function Ignored() {
	return <section data-page="ignored">ignored</section>;
}
