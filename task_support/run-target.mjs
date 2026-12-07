import assert from 'node:assert/strict';
const expected=['identity','handover','recovery'];
const target=await import('../tests/hot-views.target.mjs');
assert.deepEqual(Object.keys(target.groups??{}).sort(),[...expected].sort(),'export groups with exactly the three required functions');
for(const name of expected){
 assert.equal(typeof target.groups[name],'function');let checks=0;
 const timer=setTimeout(()=>{console.error('target group timed out',name);process.exit(3)},10000);
 try{await target.groups[name]({check(value,message){checks++;assert.ok(value,message)}});assert.ok(checks>0,`${name} executed no assertions`);console.log(`TASK_GROUP_DONE ${name} checks=${checks}`)}finally{clearTimeout(timer)}
}
console.log('TASK_TARGET_DONE');
