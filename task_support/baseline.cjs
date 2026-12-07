'use strict';
const assert = require('node:assert/strict');
const http = require('node:http');
const fs = require('node:fs/promises');
const os = require('node:os');
const path = require('node:path');
const { once } = require('node:events');
const { createApplication } = require('../app/server.cjs');
(async () => {
  const root = await fs.mkdtemp(path.join(os.tmpdir(), 'upload-baseline-'));
  const { server } = createApplication({ root });
  try {
    server.listen(0, '127.0.0.1'); await once(server, 'listening');
    const body = await fs.readFile(path.join(__dirname, '../fixtures/two-files.multipart'));
    const fixture = JSON.parse(await fs.readFile(path.join(__dirname, '../fixtures/request.json')));
    const reply = await new Promise((resolve, reject) => {
      const req = http.request({ host:'127.0.0.1', port:server.address().port, path:'/uploads', method:'POST', headers:{'Content-Type':fixture.contentType, 'Content-Length':body.length}}, res => {
        const data=[];res.on('data', c=>data.push(c));res.on('end',()=>resolve({status:res.statusCode,body:Buffer.concat(data)}));res.on('error',reject);
      });req.on('error',reject);
      req.write(body.subarray(0,157));req.end(body.subarray(157));
    });
    assert.equal(reply.status,201);const receipt=JSON.parse(reply.body);assert.deepEqual(receipt.fields,fixture.fields);assert.equal(receipt.files.length,2);
    for(let i=0;i<2;i++){assert.equal(receipt.files[i].name,fixture.files[i].name);const got=await fs.readFile(receipt.files[i].path);assert.equal(got.toString('hex'),fixture.files[i].hex);}
    const health=await new Promise((resolve,reject)=>http.get({host:'127.0.0.1',port:server.address().port,path:'/health'},r=>{let b='';r.on('data',c=>b+=c);r.on('end',()=>resolve(b));}).on('error',reject));assert.equal(health,'ready\n');
    console.log('UPLOAD_BASELINE status=201 files=2 bytes=16 fields=1 health=ready');
  } finally {await new Promise(resolve=>server.close(resolve));await fs.rm(root,{recursive:true,force:true});}
})().catch(error=>{console.error(error);process.exitCode=1;});
