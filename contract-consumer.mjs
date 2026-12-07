import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';import {assembleManual} from './src/core.mjs';
const x=JSON.parse(readFileSync(new URL('./fixtures/manual.json',import.meta.url)));
let z=assembleManual(x.source,x.variants[0]);assert.deepEqual(z.errors,[]);assert.deepEqual(z.chapters.map(c=>c.id),['intro','basic']);assert.equal(z.references[0].resolvedTarget,'basic');assert.equal(z.chapters[1].number,'2');let p=assembleManual(x.source,x.variants[1]);assert.equal(p.references[0].resolvedTarget,'advanced');
console.log('case_07162949_CONSUMER_OK');
