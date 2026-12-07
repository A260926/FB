import {suite,scenario} from '../tools/harness.mjs';
await suite('CHECK:target',async()=>{
  const {consume}=await import('../tools/consumer.mjs');await consume();
  const added=await import('./boundaries.test.mjs');if(typeof added.default!=='function')throw Error('Default tests required');await added.default();
  const example=await import('../examples/boundaries.mjs');
  await scenario('example',async({check,equal})=>{
    const root=document.createElement('main');document.body.append(root);const e=await example.mount(root);check(e.app && e.portalHost && typeof e.destroy==='function');
    e.app.open(null);equal(e.portalHost.querySelectorAll('article').length,1);e.destroy();root.remove();
  });
});
