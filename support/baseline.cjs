const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {JSDOM}=require('./runtime/node_modules/jsdom');
const root=path.resolve(__dirname,'..');
const dom=new JSDOM('<!doctype html><div id="one"></div><div id="two"></div>',{runScripts:'outside-only',pretendToBeVisual:true,url:'http://localhost/'});
const w=dom.window;
const walk=dir=>fs.readdirSync(dir,{withFileTypes:true}).flatMap(e=>e.isDirectory()?walk(path.join(dir,e.name)):e.name.endsWith('.js')?[path.join(dir,e.name)]:[]);
w.eval(fs.readFileSync(path.join(root,'vendor/immutable/dist/immutable.js'),'utf8'));
w.eval('window.modules={immutable:{value:Immutable}};window.define=function(a,b,c){var id=window.currentModule,deps=[],fn;if(typeof a==="string"){id=a;a=b;b=c;}if(Array.isArray(a)){deps=a;fn=b;}else{fn=a;}modules[id]={deps:deps,fn:fn};};window.loadModule=function(id){var m=modules[id];if(!m)throw Error("Missing "+id);if("value" in m)return m.value;function resolve(d){if(d.charAt(0)!==".")return d;var parts=id.split("/");parts.pop();d.split("/").forEach(function(x){if(x==="..")parts.pop();else if(x!==".")parts.push(x);});return parts.join("/");}return m.value=m.fn.apply(null,m.deps.map(function(d){return loadModule(resolve(d));}));};');
for(const f of walk(path.join(root,'src'))){w.currentModule=path.relative(path.join(root,'src'),f).replaceAll(path.sep,'/').replace(/\.js$/,'');w.eval(fs.readFileSync(f,'utf8'));}
const tick=()=>new Promise(r=>setTimeout(r,30));
(async()=>{
 const Scribe=w.loadModule('scribe'),UndoManager=w.loadModule('undo-manager');
 const shared=new UndoManager(40,w.document);
 const a=new Scribe(w.document.getElementById('one'),{undo:{enabled:true,manager:shared,interval:0}});
 const b=new Scribe(w.document.getElementById('two'),{undo:{enabled:true,manager:shared,interval:0}});
 a.setContent('<p>left</p>');b.setContent('<p>right</p>');await tick();
 function input(s,html){s.el.focus();const p=s.el.firstChild;const fragment=w.document.createElement('template');fragment.innerHTML=html;p.appendChild(fragment.content);const r=w.document.createRange();r.selectNodeContents(p);r.collapse(false);const q=w.getSelection();q.removeAllRanges();q.addRange(r);s.el.dispatchEvent(new w.InputEvent('input',{bubbles:true,inputType:'insertText'}));}
 input(a,'<b>A</b>');await tick();assert.equal(a.getTextContent(),'leftA');
 input(b,'<i>B</i>');await tick();assert.equal(b.getTextContent(),'rightB');
 const stack=shared.length;assert.equal(stack,2);
 shared.undo();await tick();assert.equal(a.getTextContent(),'leftA');assert.equal(b.getTextContent(),'right');
 shared.undo();await tick();assert.equal(a.getTextContent(),'left');
 shared.redo();await tick();shared.redo();await tick();
 assert.equal(a.getTextContent(),'leftA');assert.equal(b.getTextContent(),'rightB');
 let normalized=0;b.registerHTMLFormatter('normalize',html=>{normalized++;return html.replace(/<u>/g,'<strong>').replace(/<\/u>/g,'</strong>');});
 input(b,'<u>C</u>');await tick();assert.equal(b.el.querySelector('strong')?.textContent,'C');
 assert.ok(normalized>0);assert.equal(w.document.querySelector('.scribe-marker'),null);
 console.log('SCRIBE_BASELINE_OK shared-history='+stack+' values='+a.getTextContent()+'|'+b.getTextContent()+' normalized='+normalized);
 console.log('SCOPE: DOM mutation + real input handler + shared undo/redo + MutationObserver formatting; no native execCommand or browser UI');
})().catch(e=>{console.error(e);process.exitCode=1;}).finally(()=>dom.window.close());
