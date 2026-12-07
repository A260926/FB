const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const crypto = require('node:crypto');
const {PassThrough} = require('node:stream');
const {IncomingForm} = require('../lib/incoming_form');

function directory(t) {
  const dir=fs.mkdtempSync(path.join(os.tmpdir(),'formidable-baseline-'));
  t.after(()=>fs.rmSync(dir,{recursive:true,force:true})); return dir;
}
function request(type) {const req=new PassThrough(); req.headers={'content-type':type,'transfer-encoding':'chunked'};return req;}
const boundary='fixture-boundary';
const first=Buffer.from('--'+boundary+'\r\nContent-Disposition: form-data; name="label"\r\n\r\nreport\r\n--'+boundary+'\r\nContent-Disposition: form-data; name="attachments"; filename="a.txt"\r\nContent-Type: text/plain\r\n\r\nALPHA\r\n--'+boundary+'\r\nContent-Disposition: form-data; name="attachments"; filename="b.txt"\r\nContent-Type: text/plain\r\n\r\n');
const last=Buffer.from('BETA\r\n--'+boundary+'--\r\n');
function form(dir,opts={}) {return new IncomingForm({uploadDir:dir,multiples:true,keepExtensions:true,hash:'sha256',...opts});}
function digest(s){return crypto.createHash('sha256').update(s).digest('hex');}

test('existing multipart publishes first file before request completion', {timeout:5000}, async t=>{
 const dir=directory(t), req=request('multipart/form-data; boundary='+boundary), f=form(dir);
 let callbackDone=false; const events=[];
 const done=new Promise((resolve,reject)=>f.parse(req,(e,fields,files)=>{callbackDone=true;e?reject(e):resolve({fields,files});}));
 const firstFile=new Promise(resolve=>f.once('file',(_name,file)=>resolve(file)));
 f.on('file',(_n,file)=>events.push(file.name));
 req.write(first);
 const file=await firstFile;
 assert.equal(callbackDone,false); assert.equal(fs.readFileSync(file.path,'utf8'),'ALPHA');
 req.end(last);
 const {fields,files}=await done;
 assert.deepEqual(fields,{label:'report'}); assert.deepEqual(events,['a.txt','b.txt']);
 assert.equal(files.attachments.length,2);
 assert.deepEqual(files.attachments.map(x=>fs.readFileSync(x.path,'utf8')),['ALPHA','BETA']);
 assert.deepEqual(files.attachments.map(x=>x.hash),[digest('ALPHA'),digest('BETA')]);
 assert.ok(files.attachments.every(x=>path.extname(x.path)==='.txt'));
 console.log('BASELINE_FIRST_FILE_BEFORE_REQUEST_END=true files=2 hashes=verified');
});

test('existing abort callback retains already emitted first file metadata', {timeout:5000}, async t=>{
 const dir=directory(t), req=request('multipart/form-data; boundary='+boundary), f=form(dir);
 let successEnds=0; f.on('end',()=>successEnds++);
 const done=new Promise(resolve=>f.parse(req,(error,fields,files)=>resolve({error,fields,files,exists:!!files.attachments&&fs.existsSync(files.attachments.path)})));
 const firstFile=new Promise(resolve=>f.once('file',resolve));
 req.write(first); await firstFile; req.emit('aborted');
 const result=await done;
 assert.match(result.error.message,/aborted/); assert.equal(result.files.attachments.name,'a.txt');
 assert.equal(result.exists,true); assert.equal(successEnds,0); req.destroy();
 // Observe the old callback order; do not implement transaction cleanup here.
 console.log('BASELINE_ABORT_CALLBACK_HAS_FIRST_FILE=true path_exists_at_callback=true');
 await new Promise(resolve=>setTimeout(resolve,10));
});

test('existing octet stream preserves bytes and file field', {timeout:5000}, async t=>{
 const dir=directory(t), req=request('application/octet-stream'), f=form(dir);
 req.headers['x-file-name']='payload.bin';
 const done=new Promise((resolve,reject)=>f.parse(req,(e,fields,files)=>e?reject(e):resolve(files)));
 req.write(Buffer.from([0,1,255]));req.end(Buffer.from([2,3])); const files=await done;
 assert.deepEqual(fs.readFileSync(files.file.path),Buffer.from([0,1,255,2,3]));
 assert.equal(files.file.size,5); console.log('BASELINE_OCTET_BYTES=5');
});

test('existing empty multipart file and urlencoded fields', {timeout:5000}, async t=>{
 const dir=directory(t), req=request('multipart/form-data; boundary='+boundary), f=form(dir);
 const done=new Promise((resolve,reject)=>f.parse(req,(e,fields,files)=>e?reject(e):resolve(files)));
 req.end('--'+boundary+'\r\nContent-Disposition: form-data; name="empty"; filename="empty.txt"\r\nContent-Type: text/plain\r\n\r\n\r\n--'+boundary+'--\r\n');
 const files=await done;assert.equal(files.empty.size,0);assert.equal(files.empty.hash,digest(''));
 const req2=request('application/x-www-form-urlencoded'), f2=form(dir);
 const fieldsDone=new Promise((resolve,reject)=>f2.parse(req2,(e,fields)=>e?reject(e):resolve(fields)));
 req2.end('name=Ada&mode=one');assert.deepEqual(await fieldsDone,{name:'Ada',mode:'one'});
 console.log('BASELINE_EMPTY_FILE_AND_FIELDS=ok');
});
