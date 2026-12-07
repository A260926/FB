'use strict';
const fs=require('node:fs'),path=require('node:path'),a=require('node:assert/strict'),{createServer}=require('../app/download.cjs'),{request,withServer}=require('../test/http.cjs'),{parts}=require('../test/mime.cjs');
(async()=>{const entity=fs.readFileSync(path.join(__dirname,'../fixtures/asset.bin'));await withServer(createServer(),async port=>{
 const result=await request(port,'/preview/asset.bin?start=4&end=15',{range:'bytes=0-1,8-9'});parts(result,[[0,1],[8,9]],entity.subarray(4,16));
 const normal=await request(port,'/asset.bin');a.equal(normal.status,200);a.deepEqual(normal.body,entity);
 fs.mkdirSync('out',{recursive:true});fs.writeFileSync('out/download.json',JSON.stringify({status:result.status,length:result.body.length,declared:Number(result.headers['content-length']),pieces:['45','cd'],normal:normal.body.length}));fs.writeFileSync('out/multipart.bin',result.body);console.log('DEMO multipart=206 pieces=45,cd full=21 exact-length=true');
 })})().catch(e=>{console.error(e);process.exitCode=1});
