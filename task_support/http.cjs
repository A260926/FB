'use strict';
const http=require('node:http');
const fs=require('node:fs/promises');
const os=require('node:os');
const path=require('node:path');
const {createUploadHandler}=require('../app/upload.cjs');
const {boundary,build}=require('../fixtures/request.cjs');
exports.post=function post(url,parts) {
  const body=build(parts);
  return new Promise((resolve,reject)=>{
    const req=http.request(url,{method:'POST',headers:{'content-type':'multipart/form-data; boundary='+boundary,'content-length':body.length}},res=>{
      const chunks=[];res.on('data',chunk=>chunks.push(chunk));res.on('end',()=>{
        try {resolve({status:res.statusCode,body:JSON.parse(Buffer.concat(chunks).toString())});}catch(e){reject(e);}
      });res.on('error',reject);
    });req.on('error',reject);req.end(body);
  });
};
exports.withServer=async function withServer(options,run) {
  const uploadDir=await fs.mkdtemp(path.join(os.tmpdir(),'workbench-'));
  const server=http.createServer(createUploadHandler({...options,uploadDir}));
  try {
    await new Promise((resolve,reject)=>{server.once('error',reject);server.listen(0,'127.0.0.1',resolve);});
    return await run('http://127.0.0.1:'+server.address().port+'/upload',uploadDir);
  }finally{await new Promise(resolve=>server.close(resolve));await fs.rm(uploadDir,{recursive:true,force:true});}
};
