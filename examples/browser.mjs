import {createBus} from '/app/transport.mjs';import {createWindow} from '/app/window.mjs';
const workspace=new URL(location.href).searchParams.get('workspace')||'alpha';
const docs=await(await fetch('/fixtures/documents.json')).json();const bus=createBus(window.sysend);
const app=createWindow({bus,id:window.sysend.id,workspace,
  async load(doc){if(!docs[doc])throw Error('Document not found');return structuredClone(docs[doc]);},
  render(view){const main=document.querySelector('#content');main.replaceChildren();const h=document.createElement('h2');h.textContent=view.title;const t=document.createElement('textarea');t.value=view.text;main.append(h,t);document.querySelector('#status').textContent=JSON.stringify(app.snapshot(),null,2);},
  focus(){window.focus();}});
window.deskdocs=app;document.querySelector('#identity').textContent=`${workspace} / ${window.sysend.id}`;
document.querySelector('#open').onclick=()=>app.submit(crypto.randomUUID(),document.querySelector('#link').value);
window.addEventListener('beforeunload',()=>{app.dispose();bus.dispose();});
