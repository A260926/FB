import fs from 'node:fs/promises';import path from 'node:path';import {createServer} from '../server/http.mjs';
const [report,nonce,root]=process.argv.slice(2);const groups=[];
async function execute(name,fn,dir,min=1){let count=0;await fs.mkdir(dir,{recursive:true});await fn({createServer,root:dir,check(value,message){if(value!==true)throw Error(name+': '+message);count++;}});if(count<min)throw Error(name+': zero/too few assertions');groups.push({name,assertions:count});}
const consumer=await import('./consumer.mjs');await execute('fixed-production-consumer',consumer.run,path.join(root,'fixed'),25);
const tests=await import('../tests/takeover.test.mjs');if(!Array.isArray(tests.cases)||tests.cases.length<3)throw Error('missing test cases');const names=new Set();for(const [i,test]of tests.cases.entries()){if(typeof test.name!=='string'||!test.name||names.has(test.name)||typeof test.run!=='function'||test.skip)throw Error('invalid/skipped case');names.add(test.name);await execute(test.name,test.run,path.join(root,'case-'+i));}
const example=await import('../examples/takeover.mjs');if(typeof example.run!=='function')throw Error('missing example run');await execute('example',example.run,path.join(root,'example'));
await fs.writeFile(report,JSON.stringify({nonce,groups}));
