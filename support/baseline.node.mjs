import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';
import { fileURLToPath } from 'node:url';
import { assert, equal, near, assertions } from './assert.js';
const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
const timers=new Map(); let timerId=0; let clock=0; let reads=0;
const setTimer=fn=>{const id=++timerId;timers.set(id,fn);return id;};
function flush(){let count=0;while(timers.size){if(++count>100)throw Error('timer loop');const [id,fn]=timers.entries().next().value;timers.delete(id);clock++;fn();}}
function events(object={}) {return Object.assign(object,{listeners:new Map(),addEventListener(type,fn){if(!this.listeners.has(type))this.listeners.set(type,new Set());this.listeners.get(type).add(fn);},removeEventListener(type,fn){this.listeners.get(type)?.delete(fn);},emit(type){for(const fn of this.listeners.get(type)||[])fn();}});}
function rect(left,top,width,height){return {left,top,width,height,right:left+width,bottom:top+height};}
function element(doc,parent,bounds,overflow='visible') {
 return events({nodeType:1,ownerDocument:doc,parentNode:parent,style:{display:'block',overflow,overflowX:overflow,overflowY:overflow},bounds,clientLeft:0,clientTop:0,clientWidth:bounds.width,clientHeight:bounds.height,getBoundingClientRect(){reads++;return {...this.bounds};}});
}
function documentModel(width,height,frame=null) {
 const doc=events({nodeType:9,parentNode:null});
 const win=events({frameElement:frame,document:doc,performance:{now:()=>clock},getComputedStyle:node=>node.style,setTimeout:setTimer,clearTimeout:id=>timers.delete(id)});
 doc.defaultView=win;doc.documentElement=element(doc,doc,rect(0,0,width,height));doc.body=element(doc,doc.documentElement,rect(0,0,width,height));return doc;
}
const doc=documentModel(1000,800);const win=doc.defaultView;
vm.runInNewContext(fs.readFileSync(path.join(root,'intersection-observer.js'),'utf8'),{window:win,performance:win.performance,setTimeout:setTimer,clearTimeout:id=>timers.delete(id),console},{filename:'intersection-observer.js'});
const IO=win.IntersectionObserver;
assert(typeof IO==='function','actual upstream constructor installed');
const outer=element(doc,doc.body,rect(0,0,200,100),'hidden');
const parent=element(doc,outer,rect(0,0,100,80),'hidden');
const target=element(doc,parent,rect(80,10,40,40));
let records=[];let callbackThis=false;
const io=new IO(function(entries,observer){callbackThis=this===observer;records.push(...entries);},{root:outer,threshold:[1,0,0.5,0.5]});
equal(Array.from(io.thresholds),[0,0.5,1]); equal(io.rootMargin,'0px 0px 0px 0px');
io.observe(target);io.observe(target);equal(io._observationTargets.length,1);flush();
assert(callbackThis);near(records.at(-1).intersectionRatio,0.5);near(records.at(-1).intersectionRect.width,20);assert(records.at(-1).target===target,'original node identity');
const stages=[{ratio:records.at(-1).intersectionRatio,intersecting:records.at(-1).isIntersecting}];
for (const [left,ratio,intersecting] of [[40,1,true],[100,0,true],[101,0,false]]){
 target.bounds=rect(left,10,40,40);doc.emit('scroll');flush();near(records.at(-1).intersectionRatio,ratio);equal(records.at(-1).isIntersecting,intersecting);stages.push({ratio,intersecting});
}
target.bounds=rect(40,10,40,40);doc.emit('scroll');flush();
const before=records.length;target.bounds=rect(41,10,40,40);doc.emit('scroll');flush();equal(records.length,before,'unchanged threshold suppresses callback');
target.parentNode=null;doc.emit('scroll');flush();equal(records.at(-1).isIntersecting,false,'detached target removal record');
io.unobserve(target);equal(io._observationTargets.length,0);equal(io._monitoringDocuments.length,0);equal(doc.listeners.get('scroll').size,0);io.disconnect();
const margins=[];const marginTarget=element(doc,outer,rect(190,10,40,40));
const margin=new IO(entries=>margins.push(...entries),{root:outer,rootMargin:'20px',threshold:[0,0.5,1]});
margin.observe(marginTarget);flush();near(margins.at(-1).intersectionRatio,0.75);near(margins.at(-1).rootBounds.width,240);near(margins.at(-1).rootBounds.height,140);margin.disconnect();
let invalid=false;try{new IO(()=>{},{threshold:2});}catch{invalid=true;}assert(invalid,'invalid threshold rejects');
const frame=element(doc,doc.body,rect(10,200,180,120));const child=documentModel(180,120,frame);const frameTarget=element(child,child.body,rect(160,10,40,40));const framed=[];
const frameIO=new IO(entries=>framed.push(...entries),{threshold:[0,0.5,1]});frameIO.observe(frameTarget);flush();
near(framed.at(-1).intersectionRatio,0.5);near(framed.at(-1).intersectionRect.width,20);assert(framed.at(-1).target===frameTarget,'iframe node identity');equal(frameIO._monitoringDocuments.length,2);frameIO.disconnect();equal(frameIO._monitoringDocuments.length,0);equal(child.listeners.get('scroll').size,0);equal(doc.listeners.get('scroll').size,0);
assert(reads>10,'production source measured model rectangles');
console.log(JSON.stringify({scope:'CONTROLLED_DOM_AND_TIMER_MODEL_NOT_A_BROWSER',assertions:assertions(),nestedStages:stages,rootMarginRatio:0.75,sameOriginFrameRatio:0.5,geometryReads:reads,listenerCleanup:true,targetImplementation:'not_provided'},null,2));
console.log('CHECK_EXISTING_BASELINE_OK');
