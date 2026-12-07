import Driver from '/src/index.js';
import {mount,frame,wait} from './fixture.mjs';
export const cases={async baseline(check){
 const rig=await mount();let callbacks={start:0,highlight:0,reset:0};
 const d=new Driver({animate:false,allowClose:false,padding:10,onHighlightStarted:()=>callbacks.start++,onHighlighted:()=>callbacks.highlight++,onReset:()=>callbacks.reset++});
 d.defineSteps([{element:'#target',popover:{title:rig.input.title,position:'right'}},{element:'#second',popover:{title:'History',position:'right'}}]);d.start();await frame();
 const target=rig.target(),rect=target.getBoundingClientRect(),stage=document.querySelector('#driver-highlighted-element-stage'),pop=document.querySelector('#driver-popover-item');
 check(d.getHighlightedElement().getNode()===target,'real Driver selected fixture button');check(target.classList.contains('driver-highlighted-element'),'production highlight class');
 check.near(stage.getBoundingClientRect().left,rect.left-10,'stage left includes padding');check.near(stage.getBoundingClientRect().width,rect.width+20,'stage width includes padding');
 check(pop.textContent.includes(rig.input.title),'real popover text');check.near(pop.getBoundingClientRect().left,rect.right+20,'popover positioned by production code');
 await nativeClick(rect.left+rect.width/2,rect.top+rect.height/2);check.equal(rig.count.target,1,'native pointer reached target');check.equal(rig.count.trusted,1,'trusted browser input');check.equal(rig.count.submit,1,'native submit default action');
 await nativeClick(rect.left-5,rect.top+25);check.equal(rig.count.background,0,'stage padding captured pointer');
 rig.inner.scrollTop=20;d.refresh();await frame();const shifted=target.getBoundingClientRect();check.near(stage.getBoundingClientRect().top,shifted.top-10,'refresh moves stage after real nested scroll');
 check.near(document.querySelector('#driver-popover-item').getBoundingClientRect().top,shifted.top-10,'refresh moves actual popover');check.deepEqual(callbacks,{start:1,highlight:1,reset:0},'refresh does not replay callbacks');
 const replacement=rig.replace();d.refresh();await frame();check(d.getHighlightedElement().getNode()===target,'upstream keeps old node binding');check(!replacement.classList.contains('driver-highlighted-element'),'new node is not rebound upstream');
 d.reset(true);await wait(350);check(!document.querySelector('#driver-highlighted-element-stage'),'reset removed stage');check(!target.classList.contains('driver-highlighted-element'),'reset cleans detached node');check.equal(callbacks.reset,1,'one reset callback');
 rig.remove();
}};
