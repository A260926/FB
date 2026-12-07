import {SourceTextModule,createContext} from 'node:vm';
import {readFile} from 'node:fs/promises';
import assert from 'node:assert/strict';
function context(){
 const nodes=[];
 const document={head:{appendChild(n){nodes.push(n);}},createElement(){return {href:'',rel:''};},querySelector(selector){const name=selector.match(/href="([^"]+)"/)[1];return nodes.find(n=>n.href===name)||null;}};
 class Socket{constructor(){this.readyState=1;this.OPEN=1;}addEventListener(){}send(){}}
 return {nodes,ctx:createContext({document,location:{origin:'http://fixture.local',pathname:'/',reload(){throw Error('unexpected reload');}},navigator:{},URL,WebSocket:Socket,console,Date:{now:()=>12345},setTimeout,clearTimeout})};
}
for(const [path,dev] of [['src/client.js',true],['src/client-prod.js',false]]){
 const {nodes,ctx}=context();const m=new SourceTextModule(await readFile(path,'utf8'),{context:ctx});await m.link(()=>{throw Error('unexpected dependency');});await m.evaluate();
 m.namespace.style('/fixtures/base.css','/base.css');m.namespace.style('/fixtures/theme.css','/theme.css');
 assert.equal(nodes.length,2);assert.equal(nodes[0].rel,'stylesheet');assert.equal(nodes[1].href,'/fixtures/theme.css');
 const theme=nodes[1];m.namespace.style('/fixtures/theme.css','/theme.css');
 assert.equal(nodes.length,2);assert.equal(nodes[1],theme);assert.equal(theme.href,dev?'/fixtures/theme.css?t=12345':'/fixtures/theme.css');
 console.log(`${path}: links=2 duplicate=0 same_node=true href=${theme.href}`);
}
const elements=new Set();const ssr=new SourceTextModule(await readFile('src/client-prod.js','utf8'),{context:createContext({wmr:{ssr:{head:{elements}}}})});await ssr.link(()=>{});await ssr.evaluate();ssr.namespace.style('/fixtures/base.css');
assert.equal(elements.size,1);assert.equal([...elements][0].type,'link');assert.equal([...elements][0].props.href,'/fixtures/base.css');
console.log('SSR: links=1 href=/fixtures/base.css');
console.log('BASELINE PASS: production API control flow only; no browser layout claim');
