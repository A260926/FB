// Local numeric control-flow verification only. This is not a browser layout test.
import fs from 'node:fs';
import vm from 'node:vm';
import assert from 'node:assert/strict';
import path from 'node:path';
export function localBaseline(root){
  const raf=new Map();let sequence=0;
  const document={addEventListener(){},removeEventListener(){},getElementsByTagName(){return [];}};
  const window={document,requestAnimationFrame(fn){raf.set(++sequence,fn);return sequence;},cancelAnimationFrame(id){raf.delete(id);}};
  const context=vm.createContext({window,document,console,setTimeout,clearTimeout});
  vm.runInContext(fs.readFileSync(path.join(root,'output/panzoom.js'),'utf8'),context);
  const flush=()=>{for(const [id,fn] of [...raf]){raf.delete(id);fn();}};
  const rows=[];let checks=0;
  const eq=(a,b,label)=>{assert.equal(a,b,label);checks++;};
  for(const kind of ['dom','svg']){
    const listeners=new Map(),attributes=new Map();
    const owner={setAttribute(k,v){attributes.set(k,v);},addEventListener(k,fn){listeners.set(k,fn);},removeEventListener(k){listeners.delete(k);},getBoundingClientRect(){return {left:0,top:0,width:440,height:300};},getCTM(){return {a:1,b:0,c:0,d:1,e:0,f:0};},removeAttributeNS(ns,name){attributes.delete(name);}};
    const target={style:{},parentElement:owner,clientWidth:640,clientHeight:420};
    if(kind==='svg')Object.assign(target,{ownerSVGElement:owner,getCTM:()=>({a:1,b:0,c:0,d:1,e:0,f:0}),getBBox:()=>({x:0,y:0,width:640,height:420}),setAttribute(k,v){attributes.set('target:'+k,v);}});
    const camera=window.panzoom(target,{smoothScroll:false,bounds:false,enableTextSelection:true});
    flush();camera.moveTo(10,20);camera.zoomAbs(110,80,2);flush();
    const t=camera.getTransform();eq(t.x,-90,kind+' zoom x');eq(t.y,-40,kind+' zoom y');eq(t.scale,2,kind+' zoom scale');
    const rendered=kind==='dom'?target.style.transform:attributes.get('target:transform');
    eq(rendered,kind==='dom'?'matrix(2, 0, 0, 2, -90, -40)':'matrix(2 0 0 2 -90 -40)',kind+' controller matrix');
    camera.showRectangle({left:20,top:10,right:220,bottom:110});
    assert.ok(Math.abs(t.scale-2.2)<1e-12);checks++;assert.ok(Math.abs(t.x+44)<1e-12&&Math.abs(t.y-18)<1e-12);checks++;
    camera.pause();eq(listeners.size,0,kind+' pause listeners');camera.resume();eq(listeners.size,5,kind+' resume listeners');
    rows.push({kind,zoom:{x:-90,y:-40,scale:2},fit:{x:t.x,y:t.y,scale:t.scale},rendered});
    camera.dispose();eq(listeners.size,0,kind+' dispose listeners');
  }
  eq(raf.size,0,'all queued transforms cancelled');
  return {scope:'local-control-flow-only; no real DOM/layout',checks,rows};
}
