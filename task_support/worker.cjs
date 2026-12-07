const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const cfg=require('./config.json'),mode=process.argv[2],target=mode==='example'?cfg.example:cfg.target;
(async()=>{const file=path.resolve(target);assert(fs.existsSync(file),'required file missing: '+target);assert(fs.statSync(file).size>0,'empty file: '+target);const api=require(file),groups=mode==='example'?['run']:cfg.groups;const counts={};
for(const group of groups){assert.equal(typeof api[group],'function','required function '+group);assert(!api[group].skip&&!api[group].todo,'skipped group '+group);let count=0;const check=new Proxy(assert,{apply(t,thisArg,args){Reflect.apply(t,thisArg,args);count++},get(t,k){const f=t[k];return typeof f==='function'?function(...args){const result=f.apply(t,args);count++;return result}:f}});await api[group](check);assert(count>0,'no assertions in '+group);counts[group]=count;}
process.send({complete:true,mode,counts},()=>{process.disconnect();process.exit(0)});
})().catch(e=>{console.error(e.stack);process.exit(1)});
