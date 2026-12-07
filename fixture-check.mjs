import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';
const x=JSON.parse(readFileSync(new URL('./fixtures/messages.json',import.meta.url)));
assert.equal(x.values.n,3);assert(x.messages.en.includes('offset:1'));assert(x.messages.ru.includes('few'));assert.equal(x.slots.b.tag,'strong');
console.log('case_e7582b4d_INPUT_FIXTURE_OK');
