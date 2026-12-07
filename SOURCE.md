Preact upstream https://github.com/preactjs/preact
Commit 05d9e9bfbf89fd0e9d2121f7b8eb92982fcc1295
License MIT (LICENSE). src/, hooks/src/ and test-utils/src/ are unchanged upstream source and declaration files.

LinkeDOM 0.18.12 standalone worker is included unchanged under vendor/linkedom/, with ISC license and npm artifact provenance in dependency-manifest.json.

The small Node module loader resolves original extensionless source imports and the original preact package aliases; it does not change production algorithms. Node.js 20+ runs node --loader ./support/loader.mjs --test support/baseline.test.mjs. No installation, bundler, browser download or online service is needed. The DOM baseline observes node identity and native DOM listeners, not pixel layout.
