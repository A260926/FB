import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';import {makeStagePlan} from './src/core.mjs';
const x=JSON.parse(readFileSync(new URL('./fixtures/staging.json',import.meta.url)));
const p=makeStagePlan(x);assert.deepEqual(p.errors,[]);assert.equal(p.index,"ALPHA\nstable\nbeta edited\ngamma\ndelta\n");assert.equal(x.worktree,"ALPHA\nstable\nbeta edited\ngamma\ndelta extra\n");const u=makeStagePlan({...x,index:p.index,direction:'unstage',selectedBlocks:[0]});assert.deepEqual(u.errors,[]);assert.equal(u.index,"alpha\nstable\nbeta edited\ngamma\ndelta\n");
console.log('case_be7df587_CONSUMER_OK');
