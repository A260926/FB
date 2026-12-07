// A successful exit without an IPC completion record is not success.
import {readFileSync} from 'node:fs';
import {resolve} from 'node:path';
import {pathToFileURL} from 'node:url';
const cfg=JSON.parse(readFileSync('task_support/config.json','utf8'));
const cases=(await import(pathToFileURL(resolve(cfg.target)))).default;
if(!Array.isArray(cases)||!cases.length)throw Error('empty target cases');
const counts=Object.fromEntries(cfg.groups.map(g=>[g,0]));
const names=new Set();
for(const c of cases){
 if(!c||!cfg.groups.includes(c.group)||typeof c.run!=='function'||typeof c.name!=='string'||!c.name||names.has(c.group+'/'+c.name))throw Error('invalid case registration');
 names.add(c.group+'/'+c.name);let count=0;
 await c.run((condition,message='assertion failed')=>{if(condition!==true)throw Error(c.group+'/'+c.name+': '+message);count++;});
 if(!count)throw Error('case has no assertions: '+c.name);counts[c.group]+=count;
}
if(!cfg.groups.every(g=>counts[g]>0))throw Error('missing assertion group');
process.send?.({kind:'completed',counts});
console.log(cfg.label+'_CHECKS '+JSON.stringify(counts));
