import assert from 'node:assert/strict';import path from 'node:path';import {pathToFileURL} from 'node:url';
const file=process.argv[2];assert(file);const {default:register}=await import(pathToFileURL(path.resolve(file)));assert.equal(typeof register,'function');
const groups=['projection','history','collection'],cases=[],names=new Set();
const registry={add(group,name,run){assert(groups.includes(group));assert.equal(typeof run,'function');assert(!names.has(group+':'+name));names.add(group+':'+name);cases.push({group,name,run});}};
await register(registry);assert(cases.length>0);
for(const group of groups){const selected=cases.filter(c=>c.group===group);assert(selected.length>0,'missing '+group);let total=0;
 for(const c of selected){let checks=0;await c.run({check(value,message){checks++;assert.equal(value,true,message);}});assert(checks>0,'no actual checks');total+=checks;}
 console.log('GROUP '+group+' cases='+selected.length+' checks='+total+' COMPLETE');
}
console.log('TESTS_COMPLETE cases='+cases.length);
