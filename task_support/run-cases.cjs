'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
(async () => {
 const { cases } = require('../checks/shutdown.cjs');
 assert.ok(Array.isArray(cases) && cases.length > 0, 'cases must not be empty');
 const groups = new Set(), names = new Set(), report = [];
 for (const item of cases) {
  assert.ok(item && ['drain','force','isolation'].includes(item.group));
  assert.ok(typeof item.name === 'string' && item.name && !names.has(item.name));names.add(item.name);
  assert.equal(item.skip, undefined);assert.equal(item.todo,undefined);assert.equal(typeof item.run,'function');
  let count=0;const check=(condition,message)=>{++count;assert.ok(condition,message);};
  let timer;try {await Promise.race([Promise.resolve().then(()=>item.run(check)),new Promise((_,reject)=>{timer=setTimeout(()=>reject(Error('case timeout')),12000);})]);}finally{clearTimeout(timer);}
  assert.ok(count>0,'case executed zero checks: '+item.name);groups.add(item.group);report.push({group:item.group,name:item.name,checks:count});
 }
 for(const g of ['drain','force','isolation']) assert.ok(groups.has(g),'missing group '+g);
 fs.writeFileSync(path.join(__dirname,'../out/cases-result.json'),JSON.stringify({complete:true,cases:report}));
 console.log('CASES_COMPLETE '+report.length);
})().catch(error=>{console.error(error);process.exitCode=1;});
