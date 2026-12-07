const fs=require('node:fs'),path=require('node:path'),nodeAssert=require('node:assert/strict');
const mode=process.argv[2],ws=require('../index.js');
let targetFinished=false;
process.on('exit',code=>{if(mode==='target'&&code===0&&!targetFinished)process.exitCode=1;});
const api={WebSocket:ws,Receiver:require('../lib/receiver'),Sender:require('../lib/sender'),PerMessageDeflate:require('../lib/permessage-deflate')};
(async()=>{
 if(mode==='baseline')return await require('./baseline.cjs')(api);
 const file=path.resolve('test/message-stream.cjs');
 if(!fs.existsSync(file)||!fs.readFileSync(file,'utf8').trim())throw new Error('Missing target tests');
 const required=new Set(['incremental','backpressure','compression','lifecycle','compatibility']),done=new Set();let checks=0;
 const assert=new Proxy(nodeAssert,{get(obj,key){const v=obj[key];return typeof v==='function'?(...args)=>{checks++;return v(...args);}:v;}});
 const run=async(name,fn)=>{
  if(!required.has(name)||done.has(name))throw new Error('Unknown or duplicate group '+name);
  const before=checks;await fn(assert);if(checks===before)throw new Error('No assertions in '+name);
  done.add(name);console.log('PASS '+name);
 };
 const target=require(file);if(typeof target!=='function')throw new Error('Target must export async function');
 await target({...api,run});
 for(const name of required)if(!done.has(name))throw new Error('Missing group '+name);
 console.log('TARGET_PASS groups='+done.size+' assertions='+checks);
 targetFinished=true;
})().catch(e=>{console.error(e);process.exitCode=1;});
