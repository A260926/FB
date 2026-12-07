'use strict';
const {test}=require('node:test'),a=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path'),os=require('node:os'),http=require('node:http');
const send=require('../vendor/send'),{createServer}=require('../app/download.cjs'),{request,withServer}=require('./http.cjs'),{parts}=require('./mime.cjs');
const entity=fs.readFileSync(path.join(__dirname,'../fixtures/asset.bin'));
test('multipart response consumes the original production download path',async()=>{
 await withServer(createServer(),async port=>{const out=await request(port,'/preview/asset.bin',{range:'bytes=8-9,0-1'});parts(out,[[0,1],[8,9]],entity);const legacy=await request(port,'/asset.bin',{range:'bytes=0-1,8-9'});a.equal(legacy.status,200);a.deepEqual(legacy.body,entity)});
});
test('logical start/end window controls part offsets and totals',async()=>{
 await withServer(createServer(),async port=>{const out=await request(port,'/preview/asset.bin?start=4&end=15',{range:'bytes=0-1,8-9'});parts(out,[[0,1],[8,9]],entity.subarray(4,16));const merged=await request(port,'/preview/asset.bin?start=4&end=15',{range:'bytes=0-1,2-3'});a.equal(merged.status,206);a.equal(merged.body.toString(),'4567');a.equal(merged.headers['content-range'],'bytes 0-3/12')});
});
test('conditionals precede multipart and HEAD does not stream file bytes',async()=>{
 let streams=0;const s=http.createServer((req,res)=>send(req,'/asset.bin',{root:path.join(__dirname,'../fixtures'),multiRanges:true}).on('stream',()=>streams++).pipe(res));
 await withServer(s,async port=>{const initial=await request(port,'/');const before=streams;const head=await request(port,'/',{range:'bytes=0-1,8-9'},'HEAD');a.equal(head.status,206);a.equal(head.body.length,0);a.match(head.headers['content-type'],/^multipart\/byteranges/);a.equal(streams,before);
 const fresh=await request(port,'/',{range:'bytes=0-1,8-9','if-none-match':initial.headers.etag});a.equal(fresh.status,304);a.equal(fresh.body.length,0);
 const stale=await request(port,'/',{range:'bytes=0-1,8-9','if-range':'"not-the-version"'});a.equal(stale.status,200);a.deepEqual(stale.body,entity);
 const precondition=await request(port,'/',{range:'bytes=0-1,8-9','if-match':'"not-the-version"'});a.equal(precondition.status,412);
 });
});
test('headers-time atomic replacement cannot mix file versions',async()=>{
 const dir=fs.mkdtempSync(path.join(os.tmpdir(),'workbench-version-')),old=Buffer.from('0123456789abcdefghij'),replacement=Buffer.from('ABCDEFGHIJKLMNOPQRST');fs.writeFileSync(path.join(dir,'asset.bin'),old);fs.writeFileSync(path.join(dir,'next.bin'),replacement);
 let streams=0,ends=0,replaced=false;const s=http.createServer((req,res)=>send(req,'/asset.bin',{root:dir,multiRanges:true}).on('headers',()=>{if(!replaced){fs.renameSync(path.join(dir,'next.bin'),path.join(dir,'asset.bin'));replaced=true}}).on('stream',()=>streams++).on('end',()=>ends++).pipe(res));
 try{await withServer(s,async port=>{const out=await request(port,'/',{range:'bytes=0-1,18-19'});parts(out,[[0,1],[18,19]],old);a.equal(streams,2);a.equal(ends,1)})}finally{fs.rmSync(dir,{recursive:true,force:true})}
});
