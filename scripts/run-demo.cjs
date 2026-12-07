'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const file=path.join(__dirname,'shared-download.cjs');if(!fs.existsSync(file))throw Error('Missing scripts/shared-download.cjs: add the four real scenario groups.');
const {run}=require(file);if(typeof run!=='function')throw Error('shared-download.cjs must export async run({check,launch}).');
const required=['browser-coalesce','slow-reader','cancel-and-reuse','key-isolation'];let active=null,browsers=0,cdpCalls=0;const counts=Object.fromEntries(required.map(n=>[n,0]));
function check(condition,message){assert.ok(active,'Use check.group for each scenario');counts[active]++;assert.ok(condition,message);}
check.group=async(name,fn)=>{assert.ok(required.includes(name),'Unknown group '+name);assert.equal(active,null,'Nested groups are not supported');active=name;try{await fn();assert.ok(counts[name]>=4,'Need at least four content assertions in '+name);}finally{active=null;}};
const {launch}=require('./browser.cjs');
(async()=>{await run({check,launch:async options=>{browsers++;const b=await launch(options),send=b.send,evaluate=b.evaluate;b.send=(method,params)=>{cdpCalls++;return send(method,params);};b.evaluate=expression=>{cdpCalls++;return evaluate(expression);};return b;}});
assert.ok(browsers>=1&&cdpCalls>=8,'Run real browser clients for coalescing, not just a detached queue model.');for(const name of required){assert.ok(counts[name]>=4,'Missing or empty '+name);console.log(name+' assertions='+counts[name]);}console.log('SHARED_DOWNLOAD_DEMO_OK');})().catch(e=>{console.error(e.stack);process.exitCode=1;});
