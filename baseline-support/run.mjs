import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';
import assert from 'node:assert/strict';
import {fileURLToPath} from 'node:url';
import {Window} from './vendor/node_modules/happy-dom/lib/index.js';
const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
const window=new Window({url:'http://localhost/'}),document=window.document;
let clock=0,serial=0,checks=0;const timers=new Map();
function later(fn,delay=0){const id=++serial;timers.set(id,{fn,at:clock+delay});return id;}
function advance(ms){const end=clock+ms;for(;;){const next=[...timers].filter(([,t])=>t.at<=end).sort((a,b)=>a[1].at-b[1].at||a[0]-b[0])[0];if(!next)break;timers.delete(next[0]);clock=next[1].at;next[1].fn();}clock=end;}
function eq(a,b){assert.deepEqual(a,b);checks++;}
const context=vm.createContext({window,document,navigator:window.navigator,setTimeout:later,clearTimeout:id=>timers.delete(id),DOMException:window.DOMException,console});
vm.runInContext(fs.readFileSync(path.join(root,'slip.js'),'utf8'),context,{filename:'slip.js'});
function pixel(el,name,value){Object.defineProperty(el,name,{configurable:true,get:()=>value});}
function send(el,type,x,y,time){const e=new window.MouseEvent(type,{bubbles:true,cancelable:true,button:0,clientX:x,clientY:y});Object.defineProperty(e,'timeStamp',{value:time});el.dispatchEvent(e);return e;}
try{
 document.body.innerHTML='<div id="scroll"><ul id="list"><li id="a"><span class="handle">A</span></li><li id="b">B</li><li id="c">C</li></ul></div>';
 const scroller=document.getElementById('scroll'),list=document.getElementById('list');
 pixel(scroller,'scrollHeight',400);pixel(scroller,'clientHeight',160);pixel(list,'clientWidth',300);
 scroller.getBoundingClientRect=()=>({top:0,bottom:160,left:0,right:300,width:300,height:160});
 const rows=[...list.children];rows.forEach((row,i)=>{pixel(row,'offsetHeight',40);pixel(row,'offsetTop',20+i*40);row.getBoundingClientRect=()=>({top:20+i*40,bottom:60+i*40,left:0,right:300,width:300,height:40});});
 const [a,b,c]=rows;a.style.transform='scale(0.9)';
 const slip=new window.Slip(list,{scrollContainer:scroller});
 eq(list.getAttribute('role'),'listbox');eq(a.tabIndex,-1);
 const log=[];let reorderDetail;
 for(const name of ['beforeswipe','swipe','afterswipe','reorder'])list.addEventListener('slip:'+name,e=>{log.push(name);if(name==='reorder'){reorderDetail=e.detail;list.insertBefore(e.target,e.detail.insertBefore);}});
 send(a,'mousedown',0,50,0);eq(slip.state.ctor,slip.states.undecided);
 send(window,'mousemove',30,50,30);eq(slip.state.ctor,slip.states.swipe);
 const move=send(window,'mousemove',60,50,60);eq(move.defaultPrevented,true);eq(a.style.transform.includes('translate(60px,0)'),true);
 slip.cancel();eq(slip.state.ctor,slip.states.idle);eq(slip.target,null);
 advance(101);eq(a.style.transform,'scale(0.9)');eq(list.classList.contains('slip-swiping-container'),false);eq(log,['beforeswipe']);
 log.length=0;
 send(a,'mousedown',0,50,200);const vertical=send(window,'mousemove',0,90,230);
 eq(slip.state.ctor,slip.states.idle);eq(vertical.defaultPrevented,false);advance(400);eq(log,[]);eq(timers.size,0);
 list.addEventListener('slip:beforewait',e=>{if(e.target.classList.contains('handle'))e.preventDefault();});
 send(a.firstElementChild,'mousedown',0,50,700);eq(slip.state.ctor,slip.states.reorder);eq(a.classList.contains('slip-reordering'),true);
 send(window,'mousemove',0,150,750);send(window,'mouseup',0,150,760);
 eq(log,['reorder']);eq(reorderDetail.originalIndex,0);eq(reorderDetail.spliceIndex,2);eq(reorderDetail.insertBefore,null);eq([...list.children].map(n=>n.id),['b','c','a']);
 advance(101);eq(a.style.transform,'scale(0.9)');eq(a.style.zIndex,'');eq(b.style.transform,'');
 slip.detach();eq(list.hasAttribute('role'),false);send(c,'mousedown',0,50,900);eq(slip.state.ctor,slip.states.idle);
 slip.attach(list);eq(list.getAttribute('role'),'listbox');log.length=0;
 send(c,'mousedown',0,50,1000);send(window,'mousemove',30,50,1020);send(window,'mousemove',250,50,1150);send(window,'mouseup',250,50,1151);
 eq(log,['beforeswipe','swipe']);advance(101);eq(log,['beforeswipe','swipe','afterswipe']);advance(102);eq(timers.size,0);
 slip.detach();eq(slip.mouseHandlersAttached,false);
 console.log(JSON.stringify({ok:true,checks,capabilities:['legacy-swipe','cancel-return','vertical-yield','reorder-detail-and-dom','detach-attach','legacy-afterswipe']}));
}finally{timers.clear();await window.happyDOM.close();}
