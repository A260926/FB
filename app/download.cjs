'use strict';
const http=require('node:http'),path=require('node:path'),send=require('../vendor/send');
function createServer(root=path.join(__dirname,'../fixtures')){
 return http.createServer((req,res)=>{
  const url=new URL(req.url,'http://localhost'),preview=url.pathname.startsWith('/preview/');
  const asset=preview?url.pathname.slice('/preview'.length):url.pathname;
  const options={root,multiRanges:preview,index:false};
  if(url.searchParams.has('start'))options.start=Number(url.searchParams.get('start'));
  if(url.searchParams.has('end'))options.end=Number(url.searchParams.get('end'));
  send(req,asset,options).pipe(res);
 });
}
module.exports={createServer};
if(require.main===module){const s=createServer();s.listen(Number(process.env.PORT||0),'127.0.0.1',()=>console.log('LISTEN '+s.address().port));}
