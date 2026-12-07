import fs from 'node:fs';import {Window} from '../tests/runtime/node_modules/happy-dom/lib/index.js';
const [mode,nonce]=process.argv.slice(2);const window=new Window({url:'http://localhost/'});Object.assign(globalThis,{window,document:window.document,Node:window.Node,HTMLElement:window.HTMLElement,Event:window.Event,MouseEvent:window.MouseEvent});
const report={nonce,ok:false,assertions:0,groups:[]};function check(value,message){report.assertions++;if(!value)throw Error(message||'assertion failed')}
async function group(name,fn){const n=report.assertions;if(typeof fn!=='function')throw Error(name+': missing callable');await fn(check);if(n===report.assertions)throw Error(name+': zero assertions');report.groups.push({name,assertions:report.assertions-n})}
try{
 await group('baseline',(await import('../tests/baseline.test.js')).run);
 if(mode==='target'){
  await group('fixed-consumer',(await import('../test_support/component-consumer.js')).run);
  await group('components-tests',(await import('../tests/components.test.js')).run);
  const host=document.createElement('main');document.body.append(host);
  await group('interactive-example',async check=>{await (await import('../examples/recursive.js')).runExample(host,check);check(host.querySelector('[data-node]')!==null,'example renders actual directory')});
 }
 report.ok=true;
}catch(e){report.error=e.stack||String(e);process.exitCode=1}finally{fs.writeFileSync('artifacts/'+mode+'/report.json',JSON.stringify(report,null,2)+'\n');window.happyDOM.abort()}
