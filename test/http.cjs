'use strict';
const http=require('node:http');
function request(port,path,headers={},method='GET'){
 return new Promise((resolve,reject)=>{
  const q=http.request({host:'127.0.0.1',port,path,headers,method},r=>{
   const parts=[];r.on('data',x=>parts.push(x));r.on('error',reject);r.on('end',()=>resolve({status:r.statusCode,headers:r.headers,body:Buffer.concat(parts)}));
  });q.on('error',reject);q.end();
 });
}
async function withServer(server,fn){await new Promise(r=>server.listen(0,'127.0.0.1',r));try{return await fn(server.address().port)}finally{await new Promise(r=>server.close(r))}}
module.exports={request,withServer};
