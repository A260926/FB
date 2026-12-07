import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';
const x=JSON.parse(readFileSync(new URL('./fixtures/paste.json',import.meta.url)));
assert.equal(x.document.version,1);assert.equal(x.clipboard.fragment.version,999);assert(x.clipboard.html.includes('&amp;'));assert(x.tableExample.plain.includes('\t'));
console.log('case_72af729d_INPUT_FIXTURE_OK');
