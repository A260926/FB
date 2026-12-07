import assert from 'node:assert/strict';import {readFileSync} from 'node:fs';import {evaluateScene} from './src/core.mjs';
const x=JSON.parse(readFileSync(new URL('./fixtures/scenes.json',import.meta.url)));
const z=evaluateScene(x);assert.deepEqual(z.conflicts,[]);assert(z.commands.some(c=>c.device==='hvac'&&c.property==='heat'&&c.value===true&&c.ruleId==='cold'));assert(z.commands.some(c=>c.device==='lamp'&&c.property==='level'&&c.value===80));assert(z.explanations.length>=2);
console.log('case_c9c1fde8_CONSUMER_OK');
