import {makeCheck} from './checks.mjs';
const {cases}=await import('../test/export-resolution.mjs');
if(!Array.isArray(cases)||!cases.length)throw new Error('cases must be a nonempty array');
const required=new Set(['resolution','queries','incremental']),seen=new Set(),names=new Set();
for(const c of cases){
 if(!c || !required.has(c.group) || typeof c.name!=='string' || !c.name || typeof c.run!=='function' || c.skip || c.todo)throw new Error('Invalid or skipped case');
 const key=c.group+'/'+c.name;if(names.has(key))throw new Error('Duplicate case');names.add(key);
 const {check,count}=makeCheck();await c.run(check);
 if(count()===0)throw new Error('No assertions in '+key);
 seen.add(c.group);console.log('TASK_CASE_DONE '+JSON.stringify({group:c.group,name:c.name,checks:count()}));
}
if([...required].some(g=>!seen.has(g)))throw new Error('Missing case group');
console.log('TASK_SUITE_DONE');
