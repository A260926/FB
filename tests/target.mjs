import {suite,scenario} from '../tools/harness.mjs';
await suite('CHECK:target',async()=>{
  const {consume}=await import('../tools/consumer.mjs');await consume();
  const added=await import('./reveal.test.mjs');if(typeof added.default!=='function')throw Error('Test default function required');await added.default();
  const example=await import('../examples/reveal.mjs');
  await scenario('example',async({check,equal})=>{
    const root=document.createElement('main');document.body.append(root);const app=await example.mount(root);
    check(app.controller && app.inspector && app.scene && typeof app.destroy==='function');
    await app.inspector.open();equal((await app.controller.reveal()).status,'revealed');app.destroy();root.remove();
  });
});
