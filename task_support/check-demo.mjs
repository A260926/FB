import fs from 'node:fs';import assert from 'node:assert/strict';
const p='.task-output/rotation.json';assert(fs.statSync(p).size>0);const x=JSON.parse(fs.readFileSync(p,'utf8'));
for(const[k,v]of Object.entries({profile:'mira:1',token_unchanged:true,set_cookie_on_read:0,stored_primary:'blue',visits_after_write:2,logout_deleted:true}))assert.deepEqual(x[k],v,k);
console.log('ROTATION_DEMO fresh-output=valid');
