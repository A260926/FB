import {spawnSync} from 'node:child_process';
import {readFileSync} from 'node:fs';
import {resolve} from 'node:path';
import {pathToFileURL} from 'node:url';
import assert from 'node:assert/strict';
const config=JSON.parse(readFileSync(new URL('./config.json',import.meta.url)));
const target=resolve(process.argv[3]||config.target);
const marker='TASK_SCENARIOS_COMPLETE:';
if(process.argv[2]!=='--worker') {
 const r=spawnSync(process.execPath,[new URL(import.meta.url).pathname,'--worker',process.argv[2]||config.target],{encoding:'utf8',timeout:20000});
 process.stdout.write(r.stdout||'');process.stderr.write(r.stderr||'');
 const done=(r.stdout||'').split('\n').filter(x=>x.startsWith(marker));
 if(r.error||r.status!==0||done.length!==1) process.exit(1);
 try {const result=JSON.parse(done[0].slice(marker.length));assert.equal(result.length,config.groups.length);for(const [i,n] of config.groups.entries()){assert.equal(result[i].name,n);assert.ok(result[i].assertions>0);}}catch(e){console.error(e.message);process.exit(1);}
} else {
 try {
 const loaded=await import(pathToFileURL(target));const suite={...loaded.default,...loaded};const results=[];
 for(const name of config.groups){assert.equal(typeof suite[name],'function',`Missing scenario ${name}`);let count=0;const t={check(value,message){count++;assert.ok(value,message);},equal(actual,expected,message){count++;assert.deepEqual(actual,expected,message);},skip(){throw Error('Skipped scenarios are not allowed');}};await suite[name](t);assert.ok(count>0,`No assertions in ${name}`);results.push({name,assertions:count});}
 console.log(marker+JSON.stringify(results));
 }catch(e){console.error(e.stack);process.exitCode=1;}
}
