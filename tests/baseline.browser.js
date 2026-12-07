import {createHost}from '../src/host.js';import {latch}from '../src/latch.js';
export async function run(check){
 const gate=latch(),controls={paletteGate:gate};let ready=false;
 const pending=createHost({controls,root:document.getElementById('view')}).then(h=>{ready=true;return h;});
 await gate.entered;check(!ready,'async provider blocks consumer readiness');gate.release();const h=await pending;delete controls.paletteGate;
 const palette=h.app.getService('palette'),preview=h.app.getService('preview'),toolbar=h.app.getService('toolbar');
 check(h.app.getService('math').add(1,4)===5&&[...document.querySelectorAll('p')].some(p=>p.textContent==='1 + 4 = 5'),'upstream AMD math and DOM app modules');
 check(palette.color==='v1'&&h.app.getService('tokens').text==='v1/tokens','real consumes imports');
 check(h.app.services.preview===preview&&toolbar.render().includes('v1|v1/tokens|night/styles'),'real service registry');
 h.render();check(document.getElementById('view').firstChild===preview.node&&preview.node.textContent.includes('count=2'),'real preview DOM and stateful render');
 check(h.app.pluginToPackage.palette.path==='plugins/palette'&&h.app.packages.palette.includes('theme'),'upstream package metadata');
 const extra=await h.additional();check(extra.render().includes('v1/tokens')&&h.app.getService('extra')===extra,'AMD resolveConfig and additional plugin path');
 check(h.env.counts.get('plugins/preview')===1&&h.app.getService('toolbar')===toolbar,'no unintended setup');
 h.destroy();check(h.env.log.filter(x=>x[0]==='destroy').length===6,'actual onDestroy callbacks');
 check(!preview.node.isConnected,'actual preview teardown');h.destroy();check(h.env.log.filter(x=>x[0]==='destroy').length===6,'upstream repeated destroy does not repeat cleanup');
 const frame=document.createElement('iframe');frame.src='/';document.body.append(frame);await new Promise((resolve,reject)=>{frame.onload=resolve;frame.onerror=reject;});
 for(let i=0;i<100&&!frame.contentWindow.host;i++)await new Promise(r=>setTimeout(r,10));
 check(!!frame.contentWindow.host,'interactive page mounts host');
 const page=frame.contentDocument,node=page.querySelector('#preview article');page.getElementById('render').click();
 check(page.querySelector('#preview article')===node&&node.textContent.includes('count=2'),'page button updates existing node');
 frame.contentWindow.host.destroy();frame.remove();return {plugins:8,asyncRegistration:true,amd:true,dom:true};
}
