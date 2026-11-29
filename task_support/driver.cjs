const fs=require('node:fs'),path=require('node:path');
(async()=>{const result=process.argv[2],p=path.resolve('tests/occlusion.test.cjs');if(!fs.statSync(p).size)throw Error('empty test file');
const {cases}=require(p),groups=['scheduling','membership','rendering'];if(!Array.isArray(cases)||!cases.length)throw Error('zero cases');const names=new Set(),counts={};
for(const x of cases){if(!x||!groups.includes(x.group)||typeof x.name!=='string'||!x.name||typeof x.run!=='function'||names.has(x.group+'/'+x.name))throw Error('bad case');names.add(x.group+'/'+x.name);let assertions=0;await x.run((truth,message)=>{assertions++;if(!truth)throw Error(message||'check failed');});if(!assertions)throw Error('no assertions '+x.name);counts[x.group]=(counts[x.group]||0)+1;}
if(groups.some(g=>!counts[g]))throw Error('missing group');fs.writeFileSync(result,JSON.stringify({done:true,counts}));
})().catch(e=>{console.error(e.stack||e);process.exitCode=1;});
