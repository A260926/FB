import {suite,scenario,mouse,frame} from '../tools/harness.mjs';
import {mountScene} from '../app/scene.mjs';
import {createInspector} from '../app/inspector.mjs';
await suite('CHECK:baseline',async()=>{
  await scenario('positioning',async({check,equal,near})=>{
    const s=mountScene(document.body,{innerTop:20,anchorTop:50});const p=createInspector(s.anchor,s.panel);
    await p.open();const a=s.anchor.getBoundingClientRect(),b=s.panel.getBoundingClientRect();
    near(b.top,a.bottom+8,'production bottom offset');near(b.left,a.left,'production start alignment');equal(s.inner.scrollTop,0);check(!s.panel.hidden);
    p.close();check(s.panel.hidden);p.destroy();s.destroy();
  });
  await scenario('scroll-update',async({near,check})=>{
    const s=mountScene(document.body,{innerTop:20,anchorTop:80});const p=createInspector(s.anchor,s.panel);await p.open();
    let count=0;const stop=FloatingUIDOM.autoUpdate(s.anchor,s.panel,()=>{count++;p.position();},{layoutShift:false});
    const old=s.panel.getBoundingClientRect().top;s.inner.scrollTop=30;await frame();await frame();
    near(s.panel.getBoundingClientRect().top,old-30,'autoUpdate tracks scroll');check(count>=2,'observer callback count');stop();p.destroy();s.destroy();
  });
});
