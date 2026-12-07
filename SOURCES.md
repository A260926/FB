# Sources

Preact upstream https://github.com/preactjs/preact at ccd1e71e59018c09fe9c874376170b7aab52014f (tag 10.26.4), MIT. Original Git objects and inspected source are retained in the author's sources/preact checkout. Its benchmarks gitlink is unrelated to production app imports and is not included in this seed. No submodule runtime is needed.

vendor/preact.module.js and its map are unchanged files package/dist/preact.module.js and package/dist/preact.module.js.map from https://registry.npmjs.org/preact/-/preact-10.26.4.tgz. The source map embeds its sources. Distribution version matches package.json at the fixed commit; no claim of a byte-for-byte local rebuild is made. vendor/LICENSE.preact is the unchanged upstream LICENSE.

vendor/portals.js is upstream compat/src/portals.js with only `from 'preact'` changed to `from './preact.module.js'` for offline browser and Node resolution. No behavior was changed. In particular ContextProvider, Portal and createPortal are intact. This copy retains the complete production Portal render/cleanup chain, not a single copied helper.

All app/, docs/, tests/, tools/, examples to be added, HTML, CSS, package.json and README content is synthetic application context or support, not Preact source. Existing app/store.mjs implements ordinary menu state; app/view.mjs consumes Preact h/createPortal and workbench.mjs consumes render. The new boundary manager is absent. No npm dependencies, keys or external assets are required. Browser verification uses a system Chrome runtime and Node CDP runner; the Node baseline only verifies production state/VNode creation and makes no DOM claim.
