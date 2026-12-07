import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';
const x=JSON.parse(readFileSync(new URL('./fixtures/locked-script.json',import.meta.url)));
assert.equal(x.columns,16);assert.equal(x.pageRows,5);assert.equal(x.windows.length,3);assert.equal(x.windows[0].blocks[1].text.split('\n').length,5);assert.equal(x.windows[2].blocks.length,0);
console.log('case_4d8bb6a6_INPUT_FIXTURE_OK');
