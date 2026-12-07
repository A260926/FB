import assert from 'node:assert/strict';
const cases=[];
export function scenario(name,run){if(typeof name!=='string'||!name||typeof run!=='function')throw new Error('invalid scenario');cases.push({name,run})}
export async function execute(required){
  assert.equal(cases.length,new Set(cases.map(c=>c.name)).size,'duplicate scenario');
  for(const name of required)assert(cases.some(c=>c.name===name),'missing scenario '+name);
  for(const {name,run} of cases){let checks=0;const c={check(value,message){checks++;assert.ok(value,message)},equal(a,b,message){checks++;assert.deepEqual(a,b,message)}};await run(c);assert(checks>0,'no assertions '+name);console.log('PASS '+name+' assertions='+checks)}
  console.log('TARGET_PASS cases='+cases.length);
}
