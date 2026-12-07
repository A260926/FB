import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';
const x=JSON.parse(readFileSync(new URL('./fixtures/scanner.json',import.meta.url)));
assert.equal(x.config.scanMs,400);assert.equal(x.config.root.children.length,3);assert.equal(x.events.filter(e=>e.type==='press').length,3);assert(x.events.some(e=>e.type==='enable'&&!e.enabled));
console.log('case_9595255c_INPUT_FIXTURE_OK');
