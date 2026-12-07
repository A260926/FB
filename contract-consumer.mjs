import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';import {simulatePattern} from './src/core.mjs';
const x=JSON.parse(readFileSync(new URL('./fixtures/knitting.json',import.meta.url)));
const z=simulatePattern(x.pattern,'S');assert.deepEqual(z.errors,[]);assert.equal(z.rows[0].inputCount,4);assert.equal(z.rows[0].outputCount,4);assert.equal(z.rows[1].outputCount,4);assert.equal(z.rows[1].unworkedCount,0);const m=simulatePattern(x.pattern,'M');assert.equal(m.rows[1].outputCount,6);
console.log('case_93ebf091_CONSUMER_OK');
