import assert from 'node:assert/strict';import {stat} from 'node:fs/promises';import {pathToFileURL} from 'node:url';import {resolve} from 'node:path';
const file=resolve(process.argv[2]);assert.ok((await stat(file)).size>0,'nonempty regression module');
const {cases}=await import(pathToFileURL(file));assert.ok(Array.isArray(cases));
for(const name of ['syntax','graph','editing'])assert.equal(cases.filter(c=>c.name===name).length,1,'required group '+name);
let total=0;
for(const c of cases){assert.equal(typeof c.run,'function');assert.ok(!c.skip&&!c.todo,'no skipped cases');let count=0;await c.run((actual,expected,message)=>{assert.deepStrictEqual(actual,expected,message);count++;});assert.ok(count>=3,'each group needs 3 actual comparisons');total+=count;}
process.send({done:true,groups:cases.length,checks:total});
