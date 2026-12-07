import assert from 'node:assert/strict';import fs from 'node:fs/promises';import os from 'node:os';import path from 'node:path';import {createServer} from '../server/http.mjs';
const root=await fs.mkdtemp(path.join(os.tmpdir(),'workbench-upload-baseline-'));const server=await createServer({root});await new Promise(r=>server.listen(0,'127.0.0.1',r));const base='http://127.0.0.1:'+server.address().port;
try{const input=await fs.readFile(new URL('../fixtures/attachment.txt',import.meta.url));let checks=0;const query=n=>new URLSearchParams({resumableIdentifier:'fixture-attachment',resumableFilename:'attachment.txt',resumableChunkNumber:String(n),resumableChunkSize:'4',resumableTotalSize:String(input.length)});
assert.equal((await fetch(base+'/upload?'+query(1))).status,404);checks++;
for(const n of [2,1]){const response=await fetch(base+'/upload?'+query(n),{method:'POST',body:n===1?input.subarray(0,4):input.subarray(4)});assert.equal(response.status,200);checks++;assert.equal((await response.json()).status,n===2?'partly_done':'done');checks++;}
assert.equal((await fetch(base+'/upload?'+query(2))).status,200);checks++;
const download=Buffer.from(await(await fetch(base+'/download/fixture-attachment')).arrayBuffer());assert.deepEqual(download,input);checks++;
const names=await fs.readdir(path.join(root,'legacy'));assert.equal(names.filter(n=>n.startsWith('resumable-')).length,2);checks++;
console.log('BASELINE legacy HTTP checks='+checks+' chunks=2 assembled_bytes='+download.length+' order=2,1 probe=present');
}finally{await new Promise(r=>server.close(r));await fs.rm(root,{recursive:true,force:true});}
