import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';
const x=JSON.parse(readFileSync(new URL('./fixtures/catalog.json',import.meta.url)));
assert.equal(Object.keys(x.catalog).length,3);assert(x.catalog.A.some(v=>v.peerDependencies));assert.equal(x.lock.C,'2.0.0');assert.equal(x.roots.B,'=1.0.0');
console.log('case_096d7355_INPUT_FIXTURE_OK');
