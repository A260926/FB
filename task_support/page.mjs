const groups={};let active;
const check=(actual,expected,message='')=>{if(!active)throw Error('check outside group');groups[active]++;if(JSON.stringify(actual)!==JSON.stringify(expected))throw Error(message+' actual='+JSON.stringify(actual)+' expected='+JSON.stringify(expected));};
async function group(name,fn){active=name;groups[name]=0;await fn(check);if(!groups[name])throw Error('zero assertions '+name);active=null;}
try{
 const mode=new URL(location.href).searchParams.get('mode');let example;
 if(mode==='baseline'){await group('baseline',(await import('../tests/baseline.mjs')).run);}
 else{
  const tests=await import('../tests/async-cut.test.mjs');
  for(const name of ['TestPayload','TestEligibility','TestHistorySelection']){if(typeof tests[name]!=='function')throw Error('missing '+name);await group(name,tests[name]);}
  await group('consumer',(await import('./consumer.mjs')).run);
  const ex=await import('../examples/async-cut.mjs');if(typeof ex.mountExample!=='function'||typeof ex.runExample!=='function')throw Error('missing example exports');
  await group('example',async check=>{example=await (await import('./example-observer.mjs')).observeExample({example:ex,root:document.querySelector('main'),check});});
 }
 await fetch('/__report',{method:'POST',body:JSON.stringify({groups,example})});
}catch(e){await fetch('/__report',{method:'POST',body:JSON.stringify({error:e.stack??String(e)})});}
