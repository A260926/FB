import {suite,scenario,mouse,frame} from '../tools/harness.mjs';
import {mountWorkbench} from '../app/workbench.mjs';
await suite('CHECK:baseline',async()=>{
  await scenario('portal-render',async({equal,check})=>{
    const root=document.createElement('main'),host=document.createElement('div');document.body.append(root,host);
    const app=mountWorkbench(root,host);const parent=app.open(null);app.open(parent.id);
    equal(host.querySelectorAll('article').length,2);equal(root.querySelectorAll('article').length,0);check(host.querySelector('[data-layer="'+parent.id+'"]'));
    let native=0;const listener=()=>native++;document.addEventListener('click',listener);
    const b=host.querySelector('[data-action="close"]'),r=b.getBoundingClientRect();
    await mouse('mousePressed',r.x+r.width/2,r.y+r.height/2);await mouse('mouseReleased',r.x+r.width/2,r.y+r.height/2);await frame();
    equal(app.store.snapshot().length,0,'normal close removes child');equal(native,1,'native event exactly once');
    document.removeEventListener('click',listener);app.destroy();root.remove();host.remove();
  });
});
