import assert from 'node:assert/strict';
export async function runCases(cases,groupNames){
 assert.ok(Array.isArray(cases)&&cases.length>=groupNames.length,'nonempty case registry');
 const seen=new Set(),groups=new Set();let assertions=0;
 for(const c of cases){
  assert.ok(c&&groupNames.includes(c.group)&&typeof c.name==='string'&&c.name&&typeof c.run==='function','invalid case');
  assert.ok(!c.skip,'skip forbidden');assert.ok(!seen.has(c.name),'duplicate name');seen.add(c.name);
  let count=0;await c.run((ok,message)=>{count++;assert.ok(ok,message);});assert.ok(count>0,'case must assert');assertions+=count;groups.add(c.group);
 }
 assert.equal(groups.size,groupNames.length,'missing group');return {cases:cases.length,assertions};
}
