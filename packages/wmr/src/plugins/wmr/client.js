function log(...args) {
	// eslint-disable-next-line no-console
	console.info('[wmr] ', ...args);
}

const strip = url => url.replace(/[?&]t=\d+/g, '');
const addTimestamp = (url, time) => url + (/\?/.test(url) ? '&' : '?') + 't=' + time;

// A `t` query item whose raw value is a complete run of decimal digits is
// the internal cache-busting stamp; it never participates in a module's
// logical identity.
const DECIMAL_DIGITS = /^[0-9]+$/;

/**
 * Logical HMR identity for a same-origin URL without a fragment.
 *
 * Removes decimal-only `t` items while preserving the order, multiplicity
 * and raw percent-encoding of every other query item. This makes
 * `/panel.js?t=10&view=compact` and `/panel.js?view=compact&t=11` the same
 * module while keeping `view=compact` and `view=full` distinct (query items
 * other than the stamp are never discarded).
 * Returns null for URLs outside the supported scope (cross-origin or with
 * a fragment).
 *
 * @param {string} input
 * @param {string} [base]
 * @returns {string | null}
 */
export function hotModuleIdentity(input, base) {
	let parsed;
	try {
		parsed = new URL(input, base || (typeof location !== 'undefined' ? location.origin : 'http://localhost/'));
	} catch {
		return null;
	}
	if (parsed.hash) return null;

	let origin;
	try {
		origin = base ? new URL(base).origin : typeof location !== 'undefined' ? location.origin : parsed.origin;
	} catch {
		origin = parsed.origin;
	}
	if (parsed.origin !== origin) return null;

	const kept = [];
	if (parsed.search.length > 1) {
		for (const item of parsed.search.slice(1).split('&')) {
			if (item === '') continue;
			const eq = item.indexOf('=');
			const key = eq === -1 ? item : item.slice(0, eq);
			const value = eq === -1 ? '' : item.slice(eq + 1);
			if (key === 't' && DECIMAL_DIGITS.test(value)) continue;
			kept.push(item);
		}
	}
	return parsed.origin + parsed.pathname + (kept.length ? '?' + kept.join('&') : '');
}

// Path portion of a URL, for extension checks that must ignore query strings
// (e.g. `/panel.js?view=compact` still ends in `.js`).
function urlPathname(url) {
	try {
		return new URL(url).pathname;
	} catch {
		return url.split('?', 1)[0].split('#', 1)[0];
	}
}

const HAS_DOM = typeof document !== 'undefined';

const resolve = url => new URL(url, location.origin).href;
let ws;

/**
 * @param {boolean} [needsReload] Force page to reload once it's connected
 * to the server.
 */
function connect(needsReload) {
	ws = new WebSocket(location.origin.replace('http', 'ws') + '/_hmr', 'hmr');
	function sendSocketMessage(msg) {
		ws.send(JSON.stringify(msg));
	}

	ws.addEventListener('open', () => {
		log(`Connected to server.`);
		if (needsReload) {
			location.reload();
		} else {
			queue.forEach(sendSocketMessage);
			queue = [];
		}
	});

	ws.addEventListener('message', handleMessage);
	ws.addEventListener('error', handleError);
}

connect();

let errorCount = 0;
let errorOverlay;

const URL_SUFFIX = /\/(index\.html)?$/;

function handleMessage(e) {
	const data = JSON.parse(e.data);
	switch (data.type) {
		case 'reload':
			if (HAS_DOM) {
				location.reload();
			}
			break;
		case 'update':
			if (errorOverlay) {
				errorOverlay.remove();
				errorOverlay = null;
			}
			data.changes.forEach(change => {
				let url = resolve(change);
				let entry = peekEntry(url);

				if (!entry) {
					if (/\.(css|s[ac]ss|less)$/.test(urlPathname(url))) {
						const moduleUrl = url + '?module';
						const moduleEntry = peekEntry(moduleUrl);
						if (moduleEntry) {
							url = moduleUrl;
							entry = moduleEntry;
						} else {
							updateStyleSheet(url);
							return;
						}
					} else if (
						urlPathname(url).replace(URL_SUFFIX, '') ===
						location.pathname.replace(URL_SUFFIX, '')
					) {
						if (HAS_DOM) {
							location.reload();
						}
						return;
					} else {
						if (!HAS_DOM) return;
						for (const el of document.querySelectorAll('[src],[href]')) {
							// @ts-ignore-next
							const p = el.src ? 'src' : 'href';
							if (el[p] && strip(resolve(el[p])) === url) el[p] = addTimestamp(strip(el[p]), Date.now());
						}
						return;
					}
				}

				// Updates stay in the existing `changes` array and are queued
				// per logical module identity.
				enqueueUpdate(entry);
			});
			break;
		case 'info':
			log(data.message);

			if (data.kind === 'restart') {
				let timeout = setTimeout(() => {
					try {
						connect(true);
						clearTimeout(timeout);
					} catch (err) {}
				}, 1000);
			}
			break;
		case 'error': {
			errorCount++;
			errorOverlay = createErrorOverlay(data);
			let msg = data.error;
			if (data.codeFrame) {
				msg += '\n' + data.codeFrame;
			}
			console.error(msg);
			break;
		}
		default:
			log('unknown message: ', data);
	}
}

function handleError(e) {
	if (e && e.code === 'ECONNREFUSED') {
		setTimeout(connect, 1000);
	}
	log('connection error', e);
}

// HMR updates run as one serial FIFO queue. Queue tokens are module entries:
// a duplicate request for a module that is already waiting is coalesced, and
// duplicates arriving while a round is in flight create exactly one
// follow-up token (so the round is never lost and never duplicated).
const updateQueue = [];
let updating = false;

function enqueueUpdate(entry) {
	if (entry.queued) return;
	entry.queued = true;
	updateQueue.push(entry);
	if (!updating) pumpUpdates();
}

async function pumpUpdates() {
	if (updating) return;
	updating = true;
	try {
		while (updateQueue.length) {
			const entry = updateQueue.shift();
			entry.queued = false;
			try {
				await runUpdateRound(entry);
			} catch (err) {
				console.error('[wmr] hot update round failed:', err);
			}
		}
	} finally {
		updating = false;
	}
}

let stampSequence = 0;

// Every real import gets a fresh URL. The monotonic decimal suffix keeps the
// `t` stamp a complete decimal value (so identity normalization still
// ignores it) while guaranteeing a distinct URL even when Date.now is fixed;
// a browser/VM module cache can therefore never hand back the previous
// generation's exports.
function nextImportUrl(identity) {
	stampSequence += 1;
	const stamp = `${Date.now()}${String(stampSequence).padStart(6, '0')}`;
	return identity + (identity.includes('?') ? '&' : '?') + 't=' + stamp;
}

function invokeAccept(callback, module) {
	try {
		return callback({ module });
	} catch (err) {
		// A synchronously throwing accept behaves like a rejected one.
		return Promise.reject(err);
	}
}

/**
 * One explicit generation handover for a logical module identity.
 *
 * Registrations made while the candidate module evaluates are staged on
 * `entry.candidate` instead of the active registry, so candidate callbacks
 * cannot join the current round. The old accept callbacks receive the
 * candidate exports and every one of them (including async ones) is allowed
 * to settle before the old dispose callbacks run exactly once. Only then is
 * the candidate registry promoted to active for the next round.
 *
 * An import failure or any accept rejection waits for the callbacks that did
 * start to settle, discards the candidate staging and keeps the old
 * registry so a later update can retry; the old dispose is never invoked and
 * no rejection escapes. A throwing old dispose is logged without blocking
 * the promotion or the remaining queue.
 */
async function runUpdateRound(entry) {
	const oldAccepts = Array.from(entry.accept);
	const oldDisposes = Array.from(entry.dispose);
	const candidate = { accept: new Set(), dispose: new Set() };
	entry.candidate = candidate;

	const importUrl = nextImportUrl(entry.id);
	let candidateModule;
	try {
		candidateModule = await import(importUrl);
	} catch (err) {
		console.error('[wmr] hot update import failed:', err);
		entry.candidate = null;
		return;
	}

	// Start every old accept and wait for all of them (allSettled so one
	// failure does not abandon the others already running).
	const settlements = await Promise.allSettled(oldAccepts.map(cb => invokeAccept(cb, candidateModule)));
	const acceptFailures = [];
	for (const result of settlements) {
		if (result.status === 'rejected') acceptFailures.push(result.reason);
	}
	if (acceptFailures.length) {
		for (const reason of acceptFailures) console.error('[wmr] hot accept callback failed:', reason);
		// Discard the candidate generation; the old registrations stay
		// active and can be invoked again by a retry.
		entry.candidate = null;
		return;
	}

	// All old accepts completed successfully: release the old generation once.
	for (const dispose of oldDisposes) {
		try {
			const returned = dispose();
			if (returned && typeof returned.then === 'function') {
				Promise.resolve(returned).catch(err => console.error('[wmr] hot dispose callback failed:', err));
			}
		} catch (err) {
			console.error('[wmr] hot dispose callback failed:', err);
		}
	}

	// Candidate registrations take over; the following round uses them.
	entry.accept = candidate.accept;
	entry.dispose = candidate.dispose;
	entry.candidate = null;
}

const mods = new Map();

function entryIdFor(url) {
	return hotModuleIdentity(url, location.origin) || strip(url);
}

function peekEntry(url) {
	return mods.get(entryIdFor(url));
}

function getEntry(url) {
	const id = entryIdFor(url);
	let entry = mods.get(id);
	if (!entry) {
		entry = {
			id,
			accept: new Set(),
			dispose: new Set(),
			// Staged registrations of the candidate currently being imported.
			candidate: null,
			// Whether this entry already has a token in updateQueue.
			queued: false
		};
		mods.set(id, entry);
	}
	return entry;
}

let queue = [];

// HMR API
export function createHotContext(url) {
	const entry = getEntry(url);
	return {
		accept(fn) {
			if (!ws || ws.readyState !== ws.OPEN) {
				queue.push({ id: url.replace(location.origin, ''), type: 'hotAccepted' });
			} else {
				ws.send(JSON.stringify({ id: url.replace(location.origin, ''), type: 'hotAccepted' }));
			}
			registrationTarget(entry).accept.add(fn);
		},
		dispose(fn) {
			registrationTarget(entry).dispose.add(fn);
		},
		invalidate() {
			location.reload();
		}
	};
}

// While a round is importing its candidate, the candidate module's own
// accept/dispose registrations must land in the candidate staging set;
// outside a round they register with the active generation.
function registrationTarget(entry) {
	return entry.candidate || entry;
}

// CSS HMR API (for sheets imported via proxy modules)
const styles = new Map();
export function style(filename, id) {
	id = resolve(id || filename);
	let node = styles.get(id);
	if (node) {
		node.href = addTimestamp(filename, Date.now());
	} else if (HAS_DOM) {
		const node = document.createElement('link');
		node.rel = 'stylesheet';
		node.href = filename;
		document.head.appendChild(node);
		styles.set(id, node);
	}
}

function traverseSheet(sheet, target) {
	for (let i = 0; i < sheet.rules.length; i++) {
		if (sheet.rules[i].href && resolve(strip(sheet.rules[i].href)) === strip(target)) {
			return sheet.rules[i];
		} else if (sheet.rules[i].styleSheet) {
			return traverseSheet(sheet.rules[i].styleSheet, target);
		}
	}
}

// Update a non-imported stylesheet
function updateStyleSheet(url) {
	if (!HAS_DOM) return;
	const sheets = document.styleSheets;

	for (let i = 0; i < sheets.length; i++) {
		if (sheets[i].href && strip(sheets[i].href) === url) {
			// @ts-ignore
			sheets[i].ownerNode.href = addTimestamp(strip(url), Date.now());
			return true;
		}

		const found = traverseSheet(sheets[i], url);
		if (found) {
			const index = [].indexOf.call(found.parentStyleSheet.rules, found);
			const urlStr = JSON.stringify(addTimestamp(strip(url), Date.now()));
			const css = found.cssText.replace(/^(@import|@use)\s*(?:url\([^)]*\)|(['"]).*?\2)/, '$1 ' + urlStr);
			found.parentStyleSheet.insertRule(css, index);
			found.parentStyleSheet.deleteRule(index + 1);
			return true;
		}
	}
}

// Listen for iframe close events

/**
 *
 * @param {{type: "error", error: string, codeFrame: string, stack: import('errorstacks').StackFrame[]}} data
 */
function createErrorOverlay(data) {
	if (!HAS_DOM) return;
	if (errorOverlay) errorOverlay.remove();

	const iframe = document.createElement('iframe');
	iframe.style.cssText = `position: fixed; top: 0; left: 0; bottom: 0; right: 0; z-index: 99999; width: 100%; height: 100%; border: none;`;

	iframe.addEventListener('load', () => {
		const doc = iframe.contentDocument;

		/**
		 * @param {string} tag
		 * @param {Record<string, any> | null} props
		 * @param {any[]} children
		 * @returns {HTMLElement}
		 */
		function h(tag, props, ...children) {
			props = props || {};
			tag = tag.replace(/([.#])([^.#]+)/g, (s, g, i) => ((props[g == '.' ? 'className' : 'id'] = i), ''));
			const el = Object.assign(doc.createElement(tag), props);
			el.append(...children);
			return el;
		}

		const STYLE = `
		:root {
			--bg: #fff;
			--bg-code-frame: rgb(255, 0, 32, 0.1);
			--bg-active-line: #fbcecc;
			--text: #222;
			--text2: #444;
			--title: #e84644;
			--code: #333;
			font-family: sans-serif;
			line-height: 1.4;
			color: var(--text);
			background: var(--bg);
		}

		* {
			box-sizing: border-box;
		}

		@media (prefers-color-scheme: dark) {
			:root {
				--bg-code-frame: rgba(251, 93, 113, 0.2);
				--bg-active-line: #4f1919;
				--bg: #353535;
				--text: #f7f7f7;
				--text2: #ddd;
				--code: #fdd1d1;
			}
		}

		.close {
			cursor: pointer;
			position: absolute;
			top: 1rem;
			right: 1rem;
		}

		.inner {
			max-width: 48rem;
			padding: 4rem 1rem;
			margin: 0 auto;
		}

		.title {
			color: var(--title);
			font-weight: normal;
			font-size: 1.5rem;
		}

		.code-frame {
			overflow: auto;
			padding: 0.5rem;
			background: var(--bg-code-frame);
			color: var(--code);
		}
		.line {
			padding: 0.25rem 0.5rem;
		}
		.active-line {
			display: inline-block;
			width: 100%;
			background: var(--bg-active-line);
		}

		.detail {
			cursor: pointer;
			color: var(--text2);
		}
		.stack-frame {
			padding: 0.5rem 0;
		}
		.stack-name {
			color: var(--text);
		}
		.stack-loc {
			color: var(--text2);
			font-family: monospace;
		}
		`;

		const lines = data.codeFrame.split('\n').reduce((lines, line, i, arr) => {
			lines.push(
				h(
					'span',
					{
						className: 'line' + (line.startsWith('>') ? ' active-line' : '')
					},
					line
				)
			);
			if (i < arr.length - 1) lines.push('\n');
			return lines;
		}, /** @type {any} */ ([]));

		const frames = data.stack.map(frame =>
			h(
				'div.stack-frame',
				null,
				h('div.stack-name', null, frame.name),
				h('div.stack-loc', null, `${frame.fileName}:${frame.line}:${frame.column}`)
			)
		);

		doc.body.append(
			h(
				'div#wmr-error-overlay',
				null,
				h('style', null, STYLE),
				h(
					'div',
					null,
					h(
						'button.close',
						{
							onclick() {
								errorOverlay.remove();
								errorOverlay = null;
							}
						},
						'close'
					),
					h(
						'div.inner',
						null,
						h('h1.title', null, String(data.error)),
						h('pre.code-frame', null, h('code', null, ...lines)),
						h(
							'details.detail',
							null,
							h('summary', null, `${data.stack.length} stack frames were collapsed.`),
							...frames
						)
					)
				)
			)
		);
	});

	document.body.appendChild(iframe);
	return iframe;
}

/**
 * Removes the debug SW installed by Preact-CLI if it is active.
 * Overlap between WMR and Preact-CLI users shows this is a semi-common
 * and recurring issue.
 */
if ('serviceWorker' in navigator) {
	navigator.serviceWorker.getRegistrations().then(registrations => {
		for (const registration of registrations) {
			if (registration.active?.scriptURL.endsWith('/sw-debug.js')) {
				registration.unregister();
			}
		}
	});
}
