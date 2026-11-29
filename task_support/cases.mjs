import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import {pathToFileURL} from 'node:url';
const p=path.resolve(process.argv[2]);assert(fs.statSync(p).size>0,'EMPTY_TARGET');
const {default:cases}=await import(pathToFileURL(p));
assert(Array.isArray(cases)&&cases.length>0&&cases.length<10000,'ZERO_CASES');
const groups=['dependencies','transaction','rebinding'];let total=0;
for(const group of groups){let count=0,checks=0;
 for(const c of cases){assert(groups.includes(c.group)&&typeof c.name==='string'&&typeof c.run==='function','INVALID_CASE');if(c.group!==group)continue;
  let n=0,failed=false;
  await c.run((condition,message)=>{n++;if(!condition)failed=true;assert(condition,message);});
  assert(n>0&&!failed,'NO_SUCCESSFUL_ASSERTIONS');count++;checks+=n;total++;
 }
 assert(count>0&&checks>0,'MISSING_GROUP');console.log(`GROUP ${group} cases=${count} checks=${checks} COMPLETE`);
}
assert.equal(total,cases.length);console.log(`TARGET_COMPLETE cases=${total}`);
