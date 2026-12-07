import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';
const x=JSON.parse(readFileSync(new URL('./fixtures/settings.json',import.meta.url)));
assert.equal(Object.keys(x.layers).length,4);assert.equal(x.schema.mode.effect,'restart');assert.equal(x.schema.workers.effect,'live');assert(x.constraints.length);
console.log('case_8f57b6ce_INPUT_FIXTURE_OK');
