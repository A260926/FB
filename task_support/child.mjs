import assert from 'node:assert/strict';import fs from 'node:fs';import {baseline} from './baseline.mjs';import {consume} from './consumer.mjs';import {world} from './world.mjs';import {runCases} from './cases.mjs';
await baseline();await consume();
const {cases}=await import('../test/mentions.mjs');const totals=await runCases(cases,['composition','async','range']);console.log('MENTION_CASES_OK',totals.cases,totals.assertions);
const {runDemo}=await import('../examples/mentions.mjs');assert.equal(typeof runDemo,'function');const w=world();try{
 const result=await runDemo(w.document);assert.equal(result.text,'hello @李明 ! tail');assert.equal(result.mentionId,'li');assert.equal(result.requests,1);
 fs.mkdirSync('output',{recursive:true});fs.writeFileSync('output/mentions.json',JSON.stringify(result));assert.ok(fs.statSync('output/mentions.json').size>0);console.log('MENTION_EXAMPLE_OK');
}finally{await w.close();}console.log('CHECK_TARGET_COMPLETE');
