/**
 * Target suite for query-qualified, independently hot-reloadable view modules
 * (`/panel.js?view=compact` vs `/panel.js?view=full`) and the explicit
 * generation handover in the WMR client.
 *
 * The suite drives the REAL production entry points:
 *  - `wmrPlugin(...).transform` from packages/wmr/src/plugins/wmr/plugin.js
 *    (with the real vendored MagicString),
 *  - the exact `client.js` source served by that plugin, compiled as a real
 *    node:vm SourceTextModule with a WebSocket double, controllable clocks
 *    and a host dynamic-import hook that loads transformed candidate modules
 *    as real SourceTextModules linked back to the client.
 *
 * It exports the three groups required by task_support/run-target.mjs:
 * identity, handover, recovery.
 */
import assert from 'node:assert/strict';
import fs from 'node:fs/promises';
import vm from 'node:vm';
import { resolve } from 'node:path';
import { pathToFileURL } from 'node:url';
import wmrPlugin, {
	getWmrClient,
	hotModuleIdentity as pluginIdentity
} from '../packages/wmr/src/plugins/wmr/plugin.js';

const ORIGIN = 'http://app.test';
const CLIENT_FILE = new URL('../packages/wmr/src/plugins/wmr/client.js', import.meta.url);

// The plugin serves this exact source as the `wmr` virtual module.
const clientSourceFromPlugin = await getWmrClient({ hot: true });
const clientSourceOnDisk = await fs.readFile(CLIENT_FILE, 'utf8');
assert.equal(clientSourceFromPlugin, clientSourceOnDisk, 'getWmrClient serves client.js');
const clientSource = clientSourceOnDisk;

const plugin = wmrPlugin({ hot: true });

const flush = (ms = 0) => new Promise(resolveTick => setTimeout(resolveTick, ms));

function deferred() {
	let resolveDeferred;
	let rejectDeferred;
	const promise = new Promise((resolvePromise, rejectPromise) => {
		resolveDeferred = resolvePromise;
		rejectDeferred = rejectPromise;
	});
	return { promise, resolve: resolveDeferred, reject: rejectDeferred };
}

async function waitFor(predicate, label, timeoutMs = 4000) {
	const started = Date.now();
	// eslint-disable-next-line no-constant-condition
	while (true) {
		if (predicate()) return;
		if (Date.now() - started > timeoutMs) {
			throw new Error(`waitFor timed out: ${label}`);
		}
		await flush(5);
	}
}

// Any rejection that escapes the client/handover machinery fails the run.
const unhandledRejections = [];
process.on('unhandledRejection', reason => {
	unhandledRejections.push(reason);
});

/* ------------------------------------------------------------------ */
/* Fixture module sources. Every fixture is fed through the real       */
/* wmrPlugin transform and then loaded as a real VM module.            */
/* ------------------------------------------------------------------ */

/** A module whose accept/dispose callbacks are synchronous. */
function syncViewSource({ tag, gen }) {
	return `
export const view = ${JSON.stringify(tag)};
export const version = ${gen};
__hv.ev(${JSON.stringify(tag)}, 'module-eval', ${gen});
import.meta.hot.accept((next) => {
	__hv.ev(${JSON.stringify(tag)}, 'accept', ${gen}, next && next.module ? next.module.version : null);
});
import.meta.hot.dispose(() => {
	__hv.ev(${JSON.stringify(tag)}, 'dispose', ${gen});
});
`;
}

/**
 * The active (old) generation's accept is async and blocks on a
 * test-controlled gate, with an optional failure flag.
 */
function gatedOldSource({ tag, gen, gateKey, failKey }) {
	return `
export const view = ${JSON.stringify(tag)};
export const version = ${gen};
__hv.ev(${JSON.stringify(tag)}, 'module-eval', ${gen});
import.meta.hot.accept(async (next) => {
	__hv.ev(${JSON.stringify(tag)}, 'accept-start', ${gen}, next.module.version);
	await __hv.delay(${JSON.stringify(gateKey)});
	if (__hv.shouldFail(${JSON.stringify(failKey || '__never_fails__')})) {
		throw new Error(${JSON.stringify(`${tag} accept failure`)});
	}
	__hv.ev(${JSON.stringify(tag)}, 'accept-done', ${gen});
});
import.meta.hot.dispose(() => {
	__hv.ev(${JSON.stringify(tag)}, 'dispose', ${gen});
});
`;
}

/** A module whose accept throws synchronously on demand. */
function throwingSyncAcceptSource({ tag, gen, failKey }) {
	return `
export const view = ${JSON.stringify(tag)};
export const version = ${gen};
__hv.ev(${JSON.stringify(tag)}, 'module-eval', ${gen});
import.meta.hot.accept((next) => {
	__hv.ev(${JSON.stringify(tag)}, 'accept-call', ${gen}, next.module.version);
	if (__hv.shouldFail(${JSON.stringify(failKey)})) {
		throw new Error(${JSON.stringify(`${tag} sync accept boom`)});
	}
	__hv.ev(${JSON.stringify(tag)}, 'accept-ok', ${gen});
});
import.meta.hot.dispose(() => {
	__hv.ev(${JSON.stringify(tag)}, 'dispose', ${gen});
});
`;
}

/** A module whose dispose throws synchronously on demand. */
function disposeThrowSource({ tag, gen, failKey }) {
	return `
export const view = ${JSON.stringify(tag)};
export const version = ${gen};
__hv.ev(${JSON.stringify(tag)}, 'module-eval', ${gen});
import.meta.hot.accept((next) => {
	__hv.ev(${JSON.stringify(tag)}, 'accept', ${gen}, next.module.version);
});
import.meta.hot.dispose(() => {
	__hv.ev(${JSON.stringify(tag)}, 'dispose-call', ${gen});
	if (__hv.shouldFail(${JSON.stringify(failKey)})) {
		throw new Error(${JSON.stringify(`${tag} dispose boom`)});
	}
});
`;
}

/* ------------------------------------------------------------------ */
/* Harness: real client VM + WebSocket double + real VM candidates    */
/* ------------------------------------------------------------------ */

let harnessSerial = 0;

class HotHarness {
	constructor({ fixedNow = 1700000000000, withDocument = true } = {}) {
		this.serial = ++harnessSerial;
		this.events = [];
		this.sent = [];
		this.sockets = [];
		/** Exact specifier URLs passed to the client's dynamic import(). */
		this.imports = [];
		this.importRecords = [];
		this.errors = [];
		this.consoleInfo = [];
		this.pendingGates = new Map();
		this.failKeys = new Set();
		this.importFailures = 0;
		this.urlCache = new Map();
		/** identity -> queued candidate sources ({tag, source}[]) */
		this.sequences = new Map();
		this.clock = { now: fixedNow };
		this.reloadCalls = 0;
		this.ownerNode = { href: '' };
		this.transformedOutputs = new Map();

		const h = this;

		this.location = {
			origin: ORIGIN,
			pathname: '/',
			reload() {
				h.reloadCalls++;
				h.events.push(['location', 'reload']);
			}
		};

		this.documentStub = {
			styleSheets: [{ href: `${ORIGIN}/style.css`, rules: [], ownerNode: this.ownerNode }],
			querySelectorAll: () => []
		};

		// Bridge exposed to fixture modules running inside the VM context.
		this.bridge = {
			ev(module, phase, ...args) {
				h.events.push([module, phase, ...args]);
			},
			delay(key) {
				const gate = deferred();
				h.pendingGates.set(key, gate);
				return gate.promise;
			},
			shouldFail(key) {
				return h.failKeys.has(key);
			}
		};

		class FakeWebSocket {
			OPEN = 1;
			constructor(url) {
				this.url = url;
				this.readyState = 1; // OPEN
				this.listeners = {};
				h.sockets.push(this);
			}
			addEventListener(type, listener) {
				this.listeners[type] = listener;
			}
			send(data) {
				h.sent.push(JSON.parse(data));
			}
		}

		const sandbox = {
			WebSocket: FakeWebSocket,
			URL,
			location: this.location,
			navigator: {},
			console: {
				info: (...args) => h.consoleInfo.push(args.map(a => String(a)).join(' ')),
				log: (...args) => h.consoleInfo.push(args.map(a => String(a)).join(' ')),
				warn: (...args) => h.consoleInfo.push(args.map(a => String(a)).join(' ')),
				error: (...args) =>
					h.errors.push(
						args
							.map(a => (a && typeof a === 'object' && a.stack ? a.stack : String(a)))
							.join(' ')
					)
			},
			setTimeout,
			clearTimeout,
			setImmediate,
			// Fixed clock so stamp uniqueness must come from the monotonic
			// suffix rather than Date.now() alone.
			Date: { now: () => h.clock.now },
			__hv: this.bridge
		};
		if (withDocument) sandbox.document = this.documentStub;

		this.context = vm.createContext(sandbox);

		// The real client.js, isolated in a VM module with its own state.
		this.clientModule = new vm.SourceTextModule(clientSource, {
			context: this.context,
			identifier: `wmr-client-${this.serial}`,
			importModuleDynamically: specifier => this.loadCandidate(specifier)
		});
	}

	async start() {
		await this.clientModule.link(() => {});
		await this.clientModule.evaluate();
		this.api = this.clientModule.namespace;
		await flush();
		return this;
	}

	identityOf(url) {
		return this.api.hotModuleIdentity(url, ORIGIN);
	}

	emit(message) {
		const socket = this.sockets[0];
		if (!socket || typeof socket.listeners.message !== 'function') {
			throw new Error('HMR WebSocket message listener is not registered');
		}
		socket.listeners.message({ data: JSON.stringify(message) });
	}

	update(changes) {
		this.emit({ type: 'update', changes });
	}

	resolveGate(key) {
		const gate = this.pendingGates.get(key);
		if (!gate) throw new Error(`no pending gate named ${key}`);
		gate.resolve();
	}

	async waitEvent(predicate, label, timeoutMs) {
		await waitFor(() => predicate(this.events), label, timeoutMs);
	}

	/** Run the real plugin transform and emulate Rollup's resolveImportMeta. */
	transformForVm(source, id) {
		const result = plugin.transform(source, id);
		if (!result || typeof result.code !== 'string') {
			throw new Error(`wmrPlugin.transform returned no code for ${id}`);
		}
		this.transformedOutputs.set(id, result.code);
		// In the real Rollup pipeline resolveImportMeta rewrites
		// `import.meta.hot` to the injected `$IMPORT_META_HOT$` binding.
		return result.code.replace(/import\.meta\.hot/g, '$IMPORT_META_HOT$');
	}

	async compileModule({ source, id, metaUrl }) {
		const code = this.transformForVm(source, id);
		const mod = new vm.SourceTextModule(code, {
			context: this.context,
			identifier: metaUrl || id,
			initializeImportMeta(meta) {
				meta.url = metaUrl || (id.startsWith('/') ? `${ORIGIN}${id}` : `${ORIGIN}/${id}`);
			}
		});
		await mod.link(specifier => {
			if (specifier === 'wmr') return this.clientModule;
			throw new Error(`unexpected VM import specifier ${JSON.stringify(specifier)} for ${id}`);
		});
		await mod.evaluate();
		return mod;
	}

	/** Load an initial (v1) view/module through the real transform + VM. */
	async loadInitial(url, source, { id } = {}) {
		const pathId = id || (url.startsWith(ORIGIN) ? url.slice(ORIGIN.length) : url);
		const mod = await this.compileModule({ source, id: pathId, metaUrl: url });
		await flush();
		return mod;
	}

	/**
	 * Host dynamic-import implementation used by the client's `import(url)`:
	 * each URL compiles a fresh transformed candidate as a real VM module
	 * linked to the client. Exact URLs are cached like a browser module map.
	 */
	async loadCandidate(url) {
		this.imports.push(url);
		if (this.urlCache.has(url)) return this.urlCache.get(url);

		if (this.importFailures > 0) {
			this.importFailures--;
			throw new Error(`simulated dynamic import failure for ${url}`);
		}

		const identity = this.identityOf(url);
		const queue = this.sequences.get(identity);
		if (!queue || queue.length === 0) {
			throw new Error(`no candidate source configured for identity ${identity} (import ${url})`);
		}
		const entry = queue.shift();
		const source = typeof entry === 'string' ? entry : entry.source;
		const tag = (typeof entry === 'object' && entry.tag) || identity;

		const pathId = url.startsWith(ORIGIN) ? url.slice(ORIGIN.length) : url;
		const mod = await this.compileModule({ source, id: pathId, metaUrl: url });
		this.urlCache.set(url, mod);
		this.importRecords.push({ url, identity, tag, module: mod });
		this.events.push(['import', tag, url]);
		return mod;
	}

	/** Queue successive candidate sources for a path/identity. */
	setSequence(pathOrIdentity, entries) {
		const identity = pathOrIdentity.startsWith('http')
			? this.identityOf(pathOrIdentity)
			: pathOrIdentity.startsWith('/')
				? this.identityOf(`${ORIGIN}${pathOrIdentity}`)
				: pathOrIdentity;
		this.sequences.set(
			identity,
			entries.map(entry => (typeof entry === 'string' ? { source: entry } : entry))
		);
		return identity;
	}
}

const eventPos = (events, module, phase, gen) =>
	events.findIndex(e => e[0] === module && e[1] === phase && (gen === undefined || e[2] === gen));
const hasEvent = (events, module, phase, gen) => eventPos(events, module, phase, gen) !== -1;

/* ------------------------------------------------------------------ */
/* Group 1: identity                                                   */
/* ------------------------------------------------------------------ */

const identity = async t => {
	const h = await new HotHarness().start();

	// --- The REAL client identity helper (via its VM namespace) and the
	// Node-side plugin export must agree on the normalization table.
	const cases = [
		['/panel.js?t=10&view=compact', ORIGIN, `${ORIGIN}/panel.js?view=compact`],
		['/panel.js?view=compact&t=11', ORIGIN, `${ORIGIN}/panel.js?view=compact`],
		[`${ORIGIN}/panel.js?view=compact&t=123`, ORIGIN, `${ORIGIN}/panel.js?view=compact`],
		['/panel.js?view=compact', ORIGIN, `${ORIGIN}/panel.js?view=compact`],
		['/panel.js?view=full', ORIGIN, `${ORIGIN}/panel.js?view=full`],
		[
			'/panel.js?view=compact&keep=a%2Fb&keep=2&x=z%20z&t=9',
			ORIGIN,
			`${ORIGIN}/panel.js?view=compact&keep=a%2Fb&keep=2&x=z%20z`
		],
		['/panel.js?t=abc&view=compact', ORIGIN, `${ORIGIN}/panel.js?t=abc&view=compact`],
		['/panel.js?t=1&t=2&view=compact', ORIGIN, `${ORIGIN}/panel.js?view=compact`],
		['/panel.js?t=&view=compact', ORIGIN, `${ORIGIN}/panel.js?t=&view=compact`],
		['/panel.ts?t=7&view=compact', ORIGIN, `${ORIGIN}/panel.ts?view=compact`],
		['/panel.js?view=compact#section', ORIGIN, null],
		['http://other.example/panel.js?view=compact', ORIGIN, null]
	];
	for (const [input, base, expected] of cases) {
		const fromClient = h.api.hotModuleIdentity(input, base);
		const fromPlugin = pluginIdentity(input, base);
		t.check(
			fromClient === expected,
			`client identity(${input}) = ${JSON.stringify(fromClient)}, want ${JSON.stringify(expected)}`
		);
		t.check(
			fromPlugin === expected,
			`plugin identity agrees for ${input} (got ${JSON.stringify(fromPlugin)})`
		);
	}

	const compactA = h.api.hotModuleIdentity('/panel.js?t=10&view=compact', ORIGIN);
	const compactB = h.api.hotModuleIdentity('/panel.js?view=compact&t=11', ORIGIN);
	const compactPlain = h.api.hotModuleIdentity('/panel.js?view=compact', ORIGIN);
	const full = h.api.hotModuleIdentity('/panel.js?view=full', ORIGIN);
	t.check(compactA === compactB && compactB === compactPlain, 't position/value does not split compact identity');
	t.check(compactA !== full, 'compact and full are distinct logical modules');
	t.check(compactA.includes('view=compact') && full.includes('view=full'), 'non-stamp query is retained, not wiped');

	// --- Transform matrix against the real wmrPlugin.
	const plainEsm = `\nexport const value = 7;\n`;
	const hotEsm = `\nexport const value = 7;\nimport.meta.hot.accept(() => {});\n`;
	for (const id of [
		'/panel.js?view=compact',
		'/panel.ts?view=compact',
		'/panel.jsx?view=full',
		'/panel.tsx?view=compact',
		'/panel.js?t=10&view=compact',
		'/src/views/panel.tsx?view=full'
	]) {
		const out = plugin.transform(plainEsm, id);
		t.check(!!out && out.code.includes('createHotContext'), `transform injects hot context for ${id}`);
		t.check(!!out && out.code.includes("import { createHotContext as $w_h$ } from 'wmr'"), `transform imports wmr client for ${id}`);
		const hotOut = plugin.transform(hotEsm, id);
		t.check(
			!!hotOut && hotOut.code.includes('const $IMPORT_META_HOT$ = $w_h$(import.meta.url);'),
			`existing import.meta.hot path gets the injected binding for ${id}`
		);
	}
	t.check(plugin.transform(plainEsm, '/panel.css?view=compact') === undefined, 'queried CSS id is not treated as JS');
	t.check(plugin.transform(plainEsm, '/panel.worker.js?view=compact') === undefined, 'queried worker id stays excluded');
	t.check(plugin.transform(plainEsm, '\0wmr.js') === undefined, 'virtual module id stays excluded');

	// --- End-to-end: two query views loaded as real VM modules, updates sent
	// through the fake WebSocket using the two equivalent stamp forms.
	const views = await new HotHarness({ fixedNow: 1234 }).start();
	await views.loadInitial(`${ORIGIN}/panel.js?view=compact`, syncViewSource({ tag: 'compact', gen: 1 }));
	await views.loadInitial(`${ORIGIN}/panel.js?view=full`, syncViewSource({ tag: 'full', gen: 1 }));
	t.check(
		views.transformedOutputs.get('/panel.js?view=compact')?.includes('createHotContext') === true &&
			views.transformedOutputs.get('/panel.js?view=full')?.includes('createHotContext') === true,
		'the VM view modules were compiled from the real transformed query-id output'
	);
	t.check(
		views.sent.some(m => m.type === 'hotAccepted' && m.id === '/panel.js?view=compact'),
		'compact view registered hotAccepted with its query url'
	);
	t.check(
		views.sent.some(m => m.type === 'hotAccepted' && m.id === '/panel.js?view=full'),
		'full view registered hotAccepted with its query url'
	);

	views.setSequence('/panel.js?view=compact', [
		{ tag: 'compact-v2', source: syncViewSource({ tag: 'compact', gen: 2 }) },
		{ tag: 'compact-v3', source: syncViewSource({ tag: 'compact', gen: 3 }) }
	]);
	views.setSequence('/panel.js?view=full', [{ tag: 'full-v2', source: syncViewSource({ tag: 'full', gen: 2 }) }]);

	// Form A: stamp first, value 10.
	views.update(['/panel.js?t=10&view=compact']);
	await views.waitEvent(e => hasEvent(e, 'import', 'compact-v2'), 'compact round 1 candidate import');
	await views.waitEvent(e => hasEvent(e, 'compact', 'accept', 1) && e.some(x => x[0] === 'compact' && x[1] === 'accept' && x[2] === 1 && x[3] === 2), 'compact v1 accept receives v2 exports');
	const urlA = views.imports[0];
	t.check(/^http:\/\/app\.test\/panel\.js\?view=compact&t=\d+$/.test(urlA), `compact import url keeps view and appends decimal stamp: ${urlA}`);
	t.check(!urlA.includes('t=10'), 'the message stamp value t=10 is not reused as the import stamp');

	// Form B: stamp last, value 11 — must hit the SAME compact entry.
	views.update(['/panel.js?view=compact&t=11']);
	await views.waitEvent(e => e.filter(x => x[0] === 'import' && x[1] === 'compact-v3').length === 1, 'compact round 2 uses same identity');
	await views.waitEvent(e => e.some(x => x[0] === 'compact' && x[1] === 'accept' && x[2] === 2 && x[3] === 3), 'promoted compact v2 accept receives v3');
	t.check(views.imports[0] !== views.imports[1], 'equivalent forms produce distinct real import URLs');
	const stampA = urlA.match(/t=(\d+)$/)[1];
	const stampB = views.imports[1].match(/t=(\d+)$/)[1];
	t.check(/^\d+$/.test(stampA) && /^\d+$/.test(stampB) && stampA !== stampB, `stamps are full decimals and unique under fixed clock: ${stampA} / ${stampB}`);
	t.check(stampA.startsWith('1234') && stampB.startsWith('1234'), 'fixed Date.now is the stamp prefix; counter guarantees uniqueness');

	// The other view is unaffected.
	views.update(['/panel.js?view=full']);
	await views.waitEvent(e => e.some(x => x[0] === 'full' && x[1] === 'accept' && x[2] === 1 && x[3] === 2), 'full v1 accept receives v2');
	const compactUrls = views.imports.filter(u => u.includes('view=compact'));
	const fullUrls = views.imports.filter(u => u.includes('view=full'));
	t.check(compactUrls.length === 2, `compact ran exactly its two rounds (${compactUrls.length})`);
	t.check(fullUrls.length === 1, `full ran exactly its one round (${fullUrls.length})`);
	t.check(
		!views.events.some(e => e[0] === 'full' && e[1] === 'accept' && e[2] === 2),
		'full candidate callback never participates in the old round'
	);

	// --- Raw query preservation through the real client import path.
	const preservedId = '/panel.js?view=compact&keep=a%2Fb&keep=2';
	const preserved = await new HotHarness({ fixedNow: 42 }).start();
	await preserved.loadInitial(`${ORIGIN}${preservedId}`, syncViewSource({ tag: 'keep', gen: 1 }));
	preserved.setSequence(preservedId, [{ tag: 'keep-v2', source: syncViewSource({ tag: 'keep', gen: 2 }) }]);
	preserved.update(['/panel.js?view=compact&keep=a%2Fb&keep=2&t=10']);
	await preserved.waitEvent(e => e.some(x => x[0] === 'keep' && x[1] === 'accept' && x[2] === 1 && x[3] === 2), 'preserved-query module updates');
	const preservedImport = preserved.imports[0];
	t.check(
		preservedImport.startsWith(`${ORIGIN}/panel.js?view=compact&keep=a%2Fb&keep=2&t=`),
		`order/duplicates/raw encoding preserved on import URL: ${preservedImport}`
	);
	t.check(preservedImport.includes('keep=a%2Fb&keep=2'), 'duplicate query item and percent-encoded value kept verbatim');
	t.check(/&t=\d+$/.test(preservedImport), 'fresh decimal stamp appended for the real import');

	// Out of scope: fragments and cross-origin URLs must not form a module round.
	preserved.update(['/panel.js?view=compact#frag']);
	preserved.update(['http://other.example/panel.js?view=compact']);
	await flush(20);
	t.check(preserved.imports.length === 1, 'fragment/cross-origin changes do not trigger a same-origin view round');
};

/* ------------------------------------------------------------------ */
/* Group 2: handover                                                    */
/* ------------------------------------------------------------------ */

const handover = async t => {
	// --- Async old accept gates the dispose; candidate waits its turn; the
	// promoted registry handles the next round.
	const h = await new HotHarness({ fixedNow: 5000 }).start();
	await h.loadInitial(`${ORIGIN}/panel.js?view=compact`, gatedOldSource({ tag: 'compact', gen: 1, gateKey: 'compact-v1' }));
	h.setSequence('/panel.js?view=compact', [
		{ tag: 'compact-v2', source: syncViewSource({ tag: 'compact', gen: 2 }) },
		{ tag: 'compact-v3', source: syncViewSource({ tag: 'compact', gen: 3 }) },
		{ tag: 'compact-v4', source: syncViewSource({ tag: 'compact', gen: 4 }) }
	]);

	h.update(['/panel.js?view=compact']);
	await h.waitEvent(e => e.some(x => x[0] === 'compact' && x[1] === 'accept-start' && x[2] === 1 && x[3] === 2), 'old async accept starts with candidate exports v2');
	await h.waitEvent(e => hasEvent(e, 'import', 'compact-v2'), 'candidate v2 really imported through client');
	t.check(/t=\d+$/.test(h.imports[0]), `round-one import URL stamped: ${h.imports[0]}`);

	// While the async accept is pending the old generation is still live.
	t.check(!h.events.some(e => e[0] === 'compact' && e[1] === 'dispose'), 'old dispose does not run before async accept settles');
	t.check(!h.events.some(e => e[0] === 'compact' && e[1] === 'accept' && e[2] === 2), 'candidate accept does not join the current round');
	t.check(hasEvent(h.events, 'compact', 'module-eval', 2), 'candidate v2 evaluated and staged its registrations');

	h.resolveGate('compact-v1');
	await h.waitEvent(e => hasEvent(e, 'compact', 'accept-done', 1), 'old async accept completes');
	await h.waitEvent(e => hasEvent(e, 'compact', 'dispose', 1), 'old dispose released after accept completion');
	const startPos = eventPos(h.events, 'compact', 'accept-start', 1);
	const donePos = eventPos(h.events, 'compact', 'accept-done', 1);
	const disposePos = eventPos(h.events, 'compact', 'dispose', 1);
	t.check(startPos !== -1 && startPos < donePos && donePos < disposePos, 'generation order: accept-start < accept-done < dispose');
	t.check(h.events.filter(e => e[0] === 'compact' && e[1] === 'dispose' && e[2] === 1).length === 1, 'old dispose runs exactly once');

	// Next round: the candidate registrations from round one are active.
	h.update(['/panel.js?view=compact']);
	await h.waitEvent(e => e.some(x => x[0] === 'compact' && x[1] === 'accept' && x[2] === 2 && x[3] === 3), 'promoted v2 accept receives v3 exports');
	await h.waitEvent(e => hasEvent(e, 'compact', 'dispose', 2), 'promoted v2 dispose runs after its accept');
	t.check(h.events.filter(e => e[0] === 'compact' && e[1] === 'accept-start' && e[2] === 1).length === 1, 'v1 accept is never invoked again after handover');
	t.check(h.imports.length === 2, `exactly two real imports across two rounds (got ${h.imports.length})`);
	t.check(h.imports[0] !== h.imports[1], 'each round uses a different import URL');
	const stamps = h.imports.map(u => u.match(/t=(\d+)$/)[1]);
	t.check(stamps.every(s => /^\d+$/.test(s)) && new Set(stamps).size === 2, `fixed clock still yields unique decimal stamps: ${stamps.join(', ')}`);
	t.check(stamps[0] === '5000000001' && stamps[1] === '5000000002', `monotonic suffix appends to fixed clock (${stamps.join(', ')})`);

	// --- In-flight duplicate messages merge into exactly one successor round.
	const dup = await new HotHarness().start();
	await dup.loadInitial(`${ORIGIN}/panel.js?view=compact`, gatedOldSource({ tag: 'compact', gen: 1, gateKey: 'dup-gate' }));
	dup.setSequence('/panel.js?view=compact', [
		{ tag: 'dup-v2', source: syncViewSource({ tag: 'compact', gen: 2 }) },
		{ tag: 'dup-v3', source: syncViewSource({ tag: 'compact', gen: 3 }) }
	]);
	dup.update(['/panel.js?view=compact']);
	await dup.waitEvent(e => hasEvent(e, 'compact', 'accept-start', 1), 'duplicate scenario: first round in flight');
	dup.update(['/panel.js?view=compact']);
	dup.update(['/panel.js?view=compact']);
	await flush(30);
	t.check(dup.imports.length === 1, `duplicates while in flight do not start extra imports (${dup.imports.length})`);
	dup.resolveGate('dup-gate');
	await dup.waitEvent(e => e.some(x => x[0] === 'compact' && x[1] === 'accept' && x[2] === 2 && x[3] === 3), 'merged successor round still runs (v2 accept -> v3)');
	await dup.waitEvent(e => hasEvent(e, 'compact', 'dispose', 2), 'merged successor handover completes');
	await flush(30);
	t.check(dup.imports.length === 2, `three messages collapse to current + one merged successor (${dup.imports.length})`);
	t.check(hasEvent(dup.events, 'compact', 'dispose', 1), 'first generation released before successor');

	// --- Different modules execute in first-entry FIFO order.
	const fifo = await new HotHarness().start();
	await fifo.loadInitial(`${ORIGIN}/order-a.js`, gatedOldSource({ tag: 'a', gen: 1, gateKey: 'a-gate' }));
	await fifo.loadInitial(`${ORIGIN}/order-b.js`, syncViewSource({ tag: 'b', gen: 1 }));
	await fifo.loadInitial(`${ORIGIN}/order-c.js`, syncViewSource({ tag: 'c', gen: 1 }));
	fifo.setSequence('/order-a.js', [
		{ tag: 'a-v2', source: syncViewSource({ tag: 'a', gen: 2 }) },
		{ tag: 'a-v3', source: syncViewSource({ tag: 'a', gen: 3 }) }
	]);
	fifo.setSequence('/order-b.js', [{ tag: 'b-v2', source: syncViewSource({ tag: 'b', gen: 2 }) }]);
	fifo.setSequence('/order-c.js', [{ tag: 'c-v2', source: syncViewSource({ tag: 'c', gen: 2 }) }]);
	fifo.update(['/order-a.js']);
	await fifo.waitEvent(e => hasEvent(e, 'a', 'accept-start', 1), 'A round in flight');
	fifo.update(['/order-b.js']);
	fifo.update(['/order-c.js']);
	await flush(30);
	t.check(fifo.importRecords.map(r => r.tag).join(',') === 'a-v2', 'B/C wait behind the in-flight A');
	fifo.resolveGate('a-gate');
	await fifo.waitEvent(e => e.some(x => x[0] === 'c' && x[1] === 'accept' && x[2] === 1 && x[3] === 2), 'C eventually runs');
	const aDispose = eventPos(fifo.events, 'a', 'dispose', 1);
	const bAccept = eventPos(fifo.events, 'b', 'accept', 1);
	const bDispose = eventPos(fifo.events, 'b', 'dispose', 1);
	const cAccept = eventPos(fifo.events, 'c', 'accept', 1);
	const cDispose = eventPos(fifo.events, 'c', 'dispose', 1);
	t.check(aDispose !== -1 && aDispose < bAccept, 'A handover precedes B');
	t.check(bAccept !== -1 && bAccept < bDispose && bDispose < cAccept, 'B fully completes before C starts (FIFO)');
	t.check(cAccept < cDispose, 'C completes its handover');
	t.check(fifo.importRecords.map(r => r.tag).join(',') === 'a-v2,b-v2,c-v2', 'real import order matches first-entry queue order');

	// --- Multiple old accepts: every callback (sync and async) must settle
	// before the single old dispose is released.
	const multi = await new HotHarness({ fixedNow: 909 }).start();
	const multiSource = `
export const version = 1;
__hv.ev('multi', 'module-eval', 1);
import.meta.hot.accept((next) => {
	__hv.ev('multi', 'accept-sync', 1, next.module.version);
});
import.meta.hot.accept(async (next) => {
	__hv.ev('multi', 'accept-slow-start', 1, next.module.version);
	await __hv.delay('multi-slow');
	__hv.ev('multi', 'accept-slow-done', 1);
});
import.meta.hot.dispose(() => {
	__hv.ev('multi', 'dispose', 1);
});
`;
	await multi.loadInitial(`${ORIGIN}/multi.js`, multiSource);
	multi.setSequence('/multi.js', [{ tag: 'multi-v2', source: syncViewSource({ tag: 'multi', gen: 2 }) }]);
	multi.update(['/multi.js']);
	await multi.waitEvent(
		e => hasEvent(e, 'multi', 'accept-sync', 1) && hasEvent(e, 'multi', 'accept-slow-start', 1),
		'both old accepts started'
	);
	t.check(!hasEvent(multi.events, 'multi', 'dispose', 1), 'dispose waits for every accept, including the slow one');
	multi.resolveGate('multi-slow');
	await multi.waitEvent(e => hasEvent(e, 'multi', 'accept-slow-done', 1), 'slow accept settles');
	await multi.waitEvent(e => hasEvent(e, 'multi', 'dispose', 1), 'dispose released after all accepts settle');
	const multiSyncPos = eventPos(multi.events, 'multi', 'accept-sync', 1);
	const multiSlowPos = eventPos(multi.events, 'multi', 'accept-slow-done', 1);
	const multiDisposePos = eventPos(multi.events, 'multi', 'dispose', 1);
	t.check(
		multiSyncPos !== -1 && multiSlowPos !== -1 && multiSyncPos < multiDisposePos && multiSlowPos < multiDisposePos,
		'all accept callbacks complete before the old dispose'
	);
	t.check(multi.events.filter(e => e[0] === 'multi' && e[1] === 'dispose').length === 1, 'old dispose runs once with multiple accepts');

	// --- Legacy behavior still works: sync callbacks, invalidate/reload
	// messages, index change full reload and stylesheet timestamping.
	const legacy = await new HotHarness({ fixedNow: 777 }).start();
	await legacy.loadInitial(`${ORIGIN}/sync.js`, syncViewSource({ tag: 'sync', gen: 1 }));
	legacy.setSequence('/sync.js', [{ tag: 'sync-v2', source: syncViewSource({ tag: 'sync', gen: 2 }) }]);
	legacy.update(['/sync.js']);
	await legacy.waitEvent(e => e.some(x => x[0] === 'sync' && x[1] === 'accept' && x[2] === 1 && x[3] === 2), 'sync accept receives candidate');
	await legacy.waitEvent(e => hasEvent(e, 'sync', 'dispose', 1), 'sync dispose runs');
	t.check(legacy.errors.length === 0, 'sync round produced no client errors');

	const inlineHot = legacy.api.createHotContext(`${ORIGIN}/inline-invalidate.js`);
	const beforeInvalidate = legacy.reloadCalls;
	inlineHot.invalidate();
	t.check(legacy.reloadCalls === beforeInvalidate + 1, 'import.meta.hot.invalidate() still triggers the page reload');

	const beforeReloadMsg = legacy.reloadCalls;
	legacy.emit({ type: 'reload' });
	t.check(legacy.reloadCalls === beforeReloadMsg + 1, 'reload WebSocket message still reloads the page');

	const beforeIndex = legacy.reloadCalls;
	legacy.update(['/']);
	t.check(legacy.reloadCalls === beforeIndex + 1, 'update for the index URL still triggers a full reload via changes');

	legacy.update(['/style.css']);
	await flush(20);
	t.check(
		legacy.ownerNode.href === `${ORIGIN}/style.css?t=777`,
		`stylesheet update still rewrites the owner link with a timestamp (${legacy.ownerNode.href})`
	);
};

/* ------------------------------------------------------------------ */
/* Group 3: recovery                                                    */
/* ------------------------------------------------------------------ */

const recovery = async t => {
	const unhandledBefore = unhandledRejections.length;

	// --- Import failure: no accepts/disposes of the old generation,
	// candidate discarded, old registry retried successfully, then the
	// promoted candidate and another module keep moving.
	const r1 = await new HotHarness({ fixedNow: 2024 }).start();
	await r1.loadInitial(`${ORIGIN}/panel.js?view=compact`, syncViewSource({ tag: 'compact', gen: 1 }));
	r1.setSequence('/panel.js?view=compact', [
		{ tag: 'compact-v2', source: syncViewSource({ tag: 'compact', gen: 2 }) },
		{ tag: 'compact-v3', source: syncViewSource({ tag: 'compact', gen: 3 }) }
	]);
	await r1.loadInitial(`${ORIGIN}/panel.js?view=full`, syncViewSource({ tag: 'full', gen: 1 }));
	r1.setSequence('/panel.js?view=full', [{ tag: 'full-v2', source: syncViewSource({ tag: 'full', gen: 2 }) }]);

	r1.importFailures = 1;
	r1.update(['/panel.js?view=compact']);
	await r1.waitEvent(() => r1.errors.some(e => e.includes('import failed')), 'import failure is logged');
	await flush(20);
	t.check(r1.imports.length === 1, 'exactly the failed import was attempted');
	t.check(!r1.events.some(e => e[0] === 'compact' && e[1] === 'dispose'), 'import failure never calls old dispose');
	t.check(!r1.events.some(e => e[0] === 'compact' && e[1] === 'accept'), 'import failure never invokes old accepts');
	t.check(!hasEvent(r1.events, 'compact', 'module-eval', 2), 'failed candidate module is not evaluated');

	// Retry with the same retained old registration.
	r1.update(['/panel.js?view=compact']);
	await r1.waitEvent(e => e.some(x => x[0] === 'compact' && x[1] === 'accept' && x[2] === 1 && x[3] === 2), 'retry invokes retained v1 accept with v2');
	await r1.waitEvent(e => hasEvent(e, 'compact', 'dispose', 1), 'retry completes old generation release');
	t.check(r1.events.filter(e => e[0] === 'compact' && e[1] === 'dispose' && e[2] === 1).length === 1, 'dispose still exactly once after failure+retry');

	// The retried candidate (v2) is now active for the next round.
	r1.update(['/panel.js?view=compact']);
	await r1.waitEvent(e => e.some(x => x[0] === 'compact' && x[1] === 'accept' && x[2] === 2 && x[3] === 3), 'recovery candidate registry takes over');

	// Other modules continue to be processed.
	r1.update(['/panel.js?view=full']);
	await r1.waitEvent(e => e.some(x => x[0] === 'full' && x[1] === 'accept' && x[2] === 1 && x[3] === 2), 'full module updates after compact recovery');
	await r1.waitEvent(e => hasEvent(e, 'full', 'dispose', 1), 'full handover completes');

	// --- Async accept rejection: wait for the started callback to settle,
	// discard the candidate, keep the old registry, retry successfully.
	const r2 = await new HotHarness().start();
	await r2.loadInitial(`${ORIGIN}/panel.js?view=compact`, gatedOldSource({ tag: 'compact', gen: 1, gateKey: 'accept-gate', failKey: 'accept-fail' }));
	r2.setSequence('/panel.js?view=compact', [
		{ tag: 'compact-v2', source: syncViewSource({ tag: 'compact', gen: 2 }) },
		{ tag: 'compact-v3', source: syncViewSource({ tag: 'compact', gen: 3 }) },
		{ tag: 'compact-v4', source: syncViewSource({ tag: 'compact', gen: 4 }) }
	]);
	r2.failKeys.add('accept-fail');
	r2.update(['/panel.js?view=compact']);
	await r2.waitEvent(e => e.some(x => x[0] === 'compact' && x[1] === 'accept-start' && x[2] === 1 && x[3] === 2), 'failing async accept starts');
	t.check(!r2.events.some(e => e[0] === 'compact' && e[1] === 'dispose'), 'dispose waits while the rejecting accept is pending');
	r2.resolveGate('accept-gate');
	await r2.waitEvent(() => r2.errors.some(e => e.includes('accept callback failed')), 'accept rejection is logged');
	await flush(20);
	t.check(!r2.events.some(e => e[0] === 'compact' && e[1] === 'dispose'), 'accept rejection skips old dispose');
	t.check(hasEvent(r2.events, 'compact', 'module-eval', 2), 'candidate v2 was evaluated');
	t.check(!r2.events.some(e => e[0] === 'compact' && e[1] === 'accept' && e[2] === 2), 'discarded candidate callback never runs this round');
	t.check(!hasEvent(r2.events, 'compact', 'accept-done', 1), 'failed accept does not log completion');

	// Same old registration retried, now healthy.
	r2.failKeys.delete('accept-fail');
	r2.update(['/panel.js?view=compact']);
	await r2.waitEvent(e => e.some(x => x[0] === 'compact' && x[1] === 'accept-start' && x[2] === 1 && x[3] === 3), 'retry runs the same old accept with v3');
	r2.resolveGate('accept-gate');
	await r2.waitEvent(e => hasEvent(r2.events, 'compact', 'accept-done', 1), 'retried accept settles successfully');
	await r2.waitEvent(e => hasEvent(r2.events, 'compact', 'dispose', 1), 'old dispose runs only after successful retry');
	t.check(r2.events.filter(e => e[0] === 'compact' && e[1] === 'dispose' && e[2] === 1).length === 1, 'old dispose released once overall');

	// The successful retry candidate (v3) is the active generation next round.
	r2.update(['/panel.js?view=compact']);
	await r2.waitEvent(e => e.some(x => x[0] === 'compact' && x[1] === 'accept' && x[2] === 3 && x[3] === 4), 'retried candidate registry serves the next update');

	// --- Synchronous accept throw follows the same recovery path.
	const r3 = await new HotHarness().start();
	await r3.loadInitial(`${ORIGIN}/sync-throw.js`, throwingSyncAcceptSource({ tag: 'st', gen: 1, failKey: 'sync-boom' }));
	r3.setSequence('/sync-throw.js', [
		{ tag: 'st-v2', source: syncViewSource({ tag: 'st', gen: 2 }) },
		{ tag: 'st-v3', source: syncViewSource({ tag: 'st', gen: 3 }) }
	]);
	r3.failKeys.add('sync-boom');
	r3.update(['/sync-throw.js']);
	await r3.waitEvent(e => e.some(x => x[0] === 'st' && x[1] === 'accept-call' && x[2] === 1 && x[3] === 2), 'sync throwing accept invoked');
	await r3.waitEvent(() => r3.errors.some(e => e.includes('sync accept boom')), 'sync throw logged');
	await flush(20);
	t.check(!r3.events.some(e => e[0] === 'st' && e[1] === 'dispose'), 'sync accept throw skips dispose');

	r3.failKeys.delete('sync-boom');
	r3.update(['/sync-throw.js']);
	await r3.waitEvent(e => e.some(x => x[0] === 'st' && x[1] === 'accept-ok' && x[2] === 1), 'same sync registration retried and succeeds');
	await r3.waitEvent(e => hasEvent(r3.events, 'st', 'dispose', 1), 'dispose after recovered sync round');

	// --- A throwing old dispose is logged but the handover still promotes
	// and the queue keeps processing other modules.
	const r4 = await new HotHarness().start();
	await r4.loadInitial(`${ORIGIN}/dispose-bad.js`, disposeThrowSource({ tag: 'db', gen: 1, failKey: 'dispose-boom' }));
	r4.setSequence('/dispose-bad.js', [
		{ tag: 'db-v2', source: syncViewSource({ tag: 'db', gen: 2 }) },
		{ tag: 'db-v3', source: syncViewSource({ tag: 'db', gen: 3 }) }
	]);
	await r4.loadInitial(`${ORIGIN}/panel.js?view=full`, syncViewSource({ tag: 'full', gen: 1 }));
	r4.setSequence('/panel.js?view=full', [{ tag: 'full-v2', source: syncViewSource({ tag: 'full', gen: 2 }) }]);

	r4.failKeys.add('dispose-boom');
	r4.update(['/dispose-bad.js']);
	await r4.waitEvent(e => hasEvent(r4.events, 'db', 'dispose-call', 1), 'throwing dispose invoked');
	await r4.waitEvent(() => r4.errors.some(e => e.includes('dispose boom')), 'dispose error recorded, not thrown outward');
	await flush(20);
	t.check(r4.events.filter(e => e[0] === 'db' && e[1] === 'dispose-call').length === 1, 'failing dispose attempted exactly once');

	// Promotion still happened: the candidate v2 registry handles the next round.
	r4.update(['/dispose-bad.js']);
	await r4.waitEvent(e => e.some(x => x[0] === 'db' && x[1] === 'accept' && x[2] === 2 && x[3] === 3), 'handover promotion survived dispose failure');
	await r4.waitEvent(e => hasEvent(r4.events, 'db', 'dispose', 2), 'second round completes normally');

	// Other modules in the serial queue still execute.
	r4.update(['/panel.js?view=full']);
	await r4.waitEvent(e => e.some(x => x[0] === 'full' && x[1] === 'accept' && x[2] === 1 && x[3] === 2), 'full continues after a dispose error elsewhere');
	await r4.waitEvent(e => hasEvent(r4.events, 'full', 'dispose', 1), 'full handover completes');

	await flush(50);
	t.check(
		unhandledRejections.length === unhandledBefore,
		`no unhandled promise rejections during recovery (new: ${unhandledRejections.slice(unhandledBefore).map(String).join(' | ')})`
	);
};

export const groups = { identity, handover, recovery };

/* Direct execution for local iteration; task_support/run-target.mjs imports
 * this module and drives `groups` itself. */
const directEntry = process.argv[1] ? resolve(process.argv[1]) : null;
if (directEntry && import.meta.url === pathToFileURL(directEntry).href) {
	const runCheck = (value, message) => {
		if (!value) throw new assert.AssertionError({ message: message || 'check failed' });
	};
	for (const name of ['identity', 'handover', 'recovery']) {
		let checks = 0;
		await groups[name]({
			check(value, message) {
				checks++;
				runCheck(value, message);
			}
		});
		console.log(`TASK_GROUP_DONE ${name} checks=${checks}`);
	}
	console.log('TASK_TARGET_DONE');
}
