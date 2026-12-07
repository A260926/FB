import {scenario,frame} from './harness.mjs';
import {createInspector} from '../app/inspector.mjs';
import {mountScene} from '../app/scene.mjs';
import {createRevealController} from '../app/reveal.mjs';
export async function consume(){
  await scenario('production-consumer',async({equal,near,check})=>{
    const s=mountScene(document.body,{innerTop:20,anchorTop:360});const inspector=createInspector(s.anchor,s.panel);await inspector.open();
    const c=createRevealController({inspector,containers:s.containers});
    const r=await c.reveal();equal(r.status,'revealed');
    equal(s.outer.scrollTop,0,'outer stays still when inner can solve');
    near(s.inner.scrollTop,290,'minimal inner reveal');
    const a=s.anchor.getBoundingClientRect(),p=s.panel.getBoundingClientRect(),i=s.inner.getBoundingClientRect();
    check(a.top>=i.top+s.inner.clientTop+8-1,'anchor above safe start');
    check(p.bottom<=i.top+s.inner.clientTop+s.inner.clientHeight-8+1,'panel within inner safe end');
    near(p.top,a.bottom+8,'real positioning after scroll');
    const before=[s.outer.scrollTop,s.inner.scrollTop];const same=await c.reveal();equal(same.status,'revealed');equal([s.outer.scrollTop,s.inner.scrollTop],before);
    c.dispose();inspector.destroy();s.destroy();
  });
  await scenario('production-blocked',async({equal})=>{
    const s=mountScene(document.body,{innerHeight:100,panelHeight:150});const inspector=createInspector(s.anchor,s.panel);await inspector.open();
    const c=createRevealController({inspector,containers:s.containers});const before=[s.outer.scrollTop,s.inner.scrollTop];
    equal((await c.reveal()).status,'blocked');equal([s.outer.scrollTop,s.inner.scrollTop],before);c.dispose();inspector.destroy();s.destroy();
  });
  await scenario('production-cancel',async({equal})=>{
    const s=mountScene(document.body,{innerTop:20});const inspector=createInspector(s.anchor,s.panel);await inspector.open();
    const c=createRevealController({inspector,containers:s.containers});const pending=c.reveal();c.cancel();
    equal((await pending).status,'cancelled');await frame();equal(s.inner.scrollTop,0);equal(s.outer.scrollTop,0);c.dispose();inspector.destroy();s.destroy();
  });
}
