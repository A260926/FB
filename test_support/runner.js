const query=new URLSearchParams(location.search);const mode=query.get('mode');const report={nonce:query.get('nonce'),ok:false,assertions:0,groups:[]};
function check(value,message){report.assertions++;if(!value)throw Error(message||'assertion failed')}
async function group(name,fn){const before=report.assertions;await fn(check);if(report.assertions===before)throw Error(name+': zero assertions');report.groups.push({name,assertions:report.assertions-before})}
try {
 await group('baseline',(await import('../tests/baseline.test.js')).run);
 if(mode==='target'){
  await group('fixed-consumer',(await import('./component-consumer.js')).run);
  await group('components-tests',(await import('../tests/components.test.js')).run);
  const host=document.createElement('main');document.body.append(host);
  await group('interactive-example',check=>(async()=>{await (await import('../examples/recursive.js')).runExample(host,check);check(host.querySelector('[data-node]')!==null,'example renders actual directory')})());
 }
 report.ok=true;
}catch(error){report.error=error.stack||String(error)}
document.querySelector('#report').textContent=JSON.stringify(report);
