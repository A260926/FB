import assert from 'node:assert/strict';
import {pathToFileURL} from 'node:url';
import {resolve} from 'node:path';
const groups=['graph','visibility','submission'];
const list=(await import(pathToFileURL(resolve(process.argv[2])).href)).default;
assert(Array.isArray(list)&&list.length>0,'expected nonempty cases array');
assert(list.every(x=>x&&groups.includes(x.group)&&typeof x.name==='string'&&typeof x.run==='function'&&!x.skip),'invalid case');
for(const group of groups){const selected=list.filter(x=>x.group===group);assert(selected.length>0,'missing '+group);let checks=0;
 for(const entry of selected){let count=0,active=true;await entry.run((value,message='check')=>{assert(active,'late check');count++;assert.equal(value,true,message);});active=false;assert(count>0,'empty case '+entry.name);checks+=count;}
 console.log(`GROUP ${group} cases=${selected.length} checks=${checks} COMPLETE`);
}
console.log(`TARGET_COMPLETE cases=${list.length}`);
