import {createHost}from '../src/host.js';
export async function run(check){
 const root=document.createElement('main');document.body.append(root);const controls={},h=await createHost({root,controls});h.render();
 const before={preview:h.app.getService('preview'),toolbar:h.app.getService('toolbar'),styles:h.app.getService('styles'),status:h.app.getService('status')},seen=[];
 h.app.on('replaced',event=>seen.push({event,text:h.app.getService('toolbar').render()}));await h.replace(2);
 check(h.app.getService('preview')===before.preview&&h.app.getService('toolbar')===before.toolbar,'accept boundary retains instances');
 check(h.app.getService('styles')===before.styles&&h.app.getService('status')===before.status,'unchanged input branches retained');
 check(root.firstChild===before.preview.node&&before.preview.count>1&&root.textContent.includes('v2|v2/tokens'),'DOM identity and new actual bindings');
 const prepares=h.env.log.filter(x=>x[0]==='prepare');check(prepares.length===1&&prepares[0][2].join(',')==='palette,tokens','diamond final imports prepared once');
 check(seen.length===1&&seen[0].text.includes('v2|v2/tokens')&&seen[0].event.rebound.includes('plugins/preview'),'one complete publication');
 controls.rejectRebind=true;const current=h.app.getService('palette');let failed=false;try{await h.replace(3);}catch(e){failed=e.message==='rebind rejected';}
 check(failed&&h.app.getService('palette')===current&&h.app.getService('preview')===before.preview,'failed preparation preserves active graph');
 const calc=h.app.getService('calculation'),node=calc.node;
 const cfg=h.app.config.find(p=>p.packagePath==='demos/browser/plugins/math');
 await h.app.replacePlugin(cfg.packagePath,{...cfg,offset:10});
 check(h.app.getService('calculation')===calc&&calc.node===node&&node.textContent==='1 + 4 = 15','upstream app consumer accepts math rebind without replacing DOM');
 await h.destroy();check(!node.isConnected,'upstream app cleanup');root.remove();
}
