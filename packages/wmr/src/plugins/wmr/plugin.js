import { promises as fs } from 'fs';
import MagicString from 'magic-string';
import path from 'path';
import { ESM_KEYWORDS } from '../fast-cjs-plugin.js';

const BYPASS_HMR = process.env.BYPASS_HMR === 'true';

// @ts-ignore
const __filename = import.meta.url;
// rollup-inline-files
const wmrClientPromise = fs.readFile(new URL('./client.js', __filename), 'utf-8');
const wmrProdClientPromise = fs.readFile(new URL('./client-prod.js', __filename), 'utf-8');

/**
 * Logical identity of a same-origin HMR URL without a fragment.
 *
 * Must stay in sync with `hotModuleIdentity` in `client.js` (the client is
 * read as a standalone source string and cannot import this module). A `t`
 * query item whose raw value is a complete run of decimal digits is the
 * internal cache stamp and is dropped; every other query item keeps its
 * order, multiplicity and raw encoding.
 *
 * @param {string} input
 * @param {string} [base]
 * @returns {string | null}
 */
export function hotModuleIdentity(input, base = 'http://localhost/') {
	let parsed;
	try {
		parsed = new URL(input, base);
	} catch {
		return null;
	}
	if (parsed.hash) return null;
	let origin;
	try {
		origin = new URL(base).origin;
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
			if (key === 't' && /^[0-9]+$/.test(value)) continue;
			kept.push(item);
		}
	}
	return parsed.origin + parsed.pathname + (kept.length ? '?' + kept.join('&') : '');
}

// Extension checks operate on the request path, not the full id: view modules
// arrive as `/panel.js?view=compact` (and may carry the internal `t` stamp),
// so testing the whole id against `/\.[tj]sx?$/` would skip them.
function hotRequestPath(id) {
	return id.split('?', 1)[0].split('#', 1)[0];
}

export function getWmrClient({ hot = true } = {}) {
	if (BYPASS_HMR) hot = false;
	return hot ? wmrClientPromise : wmrProdClientPromise;
}

/**
 * Implements Hot Module Replacement.
 * Conforms to the {@link esm-hmr https://github.com/pikapkg/esm-hmr} spec.
 * @param {object} options
 * @param {boolean} [options.hot]
 * @param {boolean} [options.sourcemap]
 * @returns {import('rollup').Plugin}
 */
export default function wmrPlugin({ hot = true, sourcemap } = {}) {
	if (BYPASS_HMR) hot = false;

	return {
		name: 'wmr',
		resolveId(s) {
			if (s == 'wmr') return '\0wmr.js';
		},
		load(s) {
			if (s == '\0wmr.js') return getWmrClient({ hot });
		},
		resolveImportMeta(property) {
			if (property === 'hot') {
				return hot ? `$IMPORT_META_HOT$` : 'undefined';
			}
			return null;
		},
		transform(code, id) {
			const ch = id[0];
			const requestPath = hotRequestPath(id);
			if (ch === '\0' || !/\.[tj]sx?$/.test(requestPath) || /\.worker\.[tj]sx?$/.test(requestPath)) return;
			let hasHot = /(import\.meta\.hot|\$IMPORT_META_HOT\$)/.test(code);
			let before = '';
			let after = '';

			// stub webpack-style `module.hot` using `import.meta.hot`:
			if (code.match(/module\.hot/)) {
				hasHot = true;
				before += `const module={${hot ? 'hot:import.meta.hot' : ''}};\n`;
			}

			const hasEsmKeywords = ESM_KEYWORDS.test(code);

			if ((!hasHot && !hot) || !hasEsmKeywords) return null;

			const s = new MagicString(code, {
				filename: id,
				// Typings from MagicString are wrong, see: https://github.com/Rich-Harris/magic-string/pull/182
				// @ts-ignore
				indentExclusionRanges: undefined
			});

			if (hot) {
				if (!hasHot) {
					s.append(`\nimport { createHotContext as $w_h$ } from 'wmr'; $w_h$(import.meta.url);\n`);
				} else {
					s.append(after);
					s.prepend(
						`import { createHotContext as $w_h$ } from 'wmr';\nconst $IMPORT_META_HOT$ = $w_h$(import.meta.url);\n${before}`
					);
				}
			} else if (!BYPASS_HMR) {
				// TODO: this should be able to be omitted unconditionally.
				s.prepend(`const $IMPORT_META_HOT$ = undefined;${before}`);
			}

			return {
				code: s.toString(),
				map: sourcemap ? s.generateMap({ source: id, file: path.posix.basename(id), includeContent: true }) : null
			};
		}
	};
}
