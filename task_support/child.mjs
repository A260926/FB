import assert from 'node:assert/strict';import fs from 'node:fs';
import {baseline} from './baseline.mjs';import {consume} from './consumer.mjs';import {world} from './world.mjs';
const groupNames=['structure','selection','history'];
await baseline();await consume();
const {cases}=await import('../test/block-move.mjs');assert.ok(Array.isArray(cases)&&cases.length>=3,'nonempty case registry');
const {runCases}=await import('./cases.mjs');const totals=await runCases(cases,groupNames);console.log('MOVE_CASES_OK',totals.cases,totals.assertions);
const {runDemo}=await import('../examples/block-move.mjs');assert.equal(typeof runDemo,'function');const w=world();try{
 const result=await runDemo(w.document);assert.deepEqual(result.order,['乙','甲','丙']);assert.deepEqual(result.undoOrder,['甲','乙','丙']);assert.deepEqual(result.redoOrder,['乙','甲','丙']);
 fs.mkdirSync('output',{recursive:true});fs.writeFileSync('output/block-move.json',JSON.stringify(result));assert.ok(fs.statSync('output/block-move.json').size>0);console.log('MOVE_EXAMPLE_OK');
}finally{await w.close();}
console.log('CHECK_TARGET_COMPLETE');
