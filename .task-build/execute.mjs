import assert from 'node:assert/strict';
import {runBaseline} from './baseline.mjs';
runBaseline();
if(process.argv[2]==='target') {
 const target=await import('./tests/branching-history.mjs');
 assert.equal(typeof target.run,'function');let count=0;
 await target.run((condition,message)=>{assert.ok(condition,message);count++;});
 assert.ok(count>0,'No target assertions');
 console.log('TARGET_ASSERTIONS '+count);
}
console.log('RUN_COMPLETED '+process.argv[3]);
