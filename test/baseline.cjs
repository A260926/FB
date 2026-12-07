'use strict';
const a=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path');
const {createServer}=require('../app/download.cjs'),{request,withServer}=require('./http.cjs');
(async()=>{const expected=fs.readFileSync(path.join(__dirname,'../fixtures/asset.bin'));await withServer(createServer(),async port=>{
 const all=await request(port,'/asset.bin');a.equal(all.status,200);a.deepEqual(all.body,expected);
 const one=await request(port,'/asset.bin',{range:'bytes=2-4'});a.equal(one.status,206);a.equal(one.body.toString(),'234');a.equal(one.headers['content-range'],'bytes 2-4/21');
 const multi=await request(port,'/asset.bin',{range:'bytes=0-1,8-9'});a.equal(multi.status,200);a.deepEqual(multi.body,expected);
 const fresh=await request(port,'/asset.bin',{'if-none-match':all.headers.etag});a.equal(fresh.status,304);a.equal(fresh.body.length,0);
 console.log('BASELINE full=21 single=234 multi-fallback=200 fresh=304');
 })})().catch(e=>{console.error(e);process.exitCode=1});
