import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';
const x=JSON.parse(readFileSync(new URL('./fixtures/manual.json',import.meta.url)));
assert.equal(x.source.chapters.length,3);assert.equal(x.variants.length,2);assert.equal(x.source.chapters[1].title,x.source.chapters[2].title);assert(x.source.chapters[0].body[0].fallback.length);
console.log('case_07162949_INPUT_FIXTURE_OK');
