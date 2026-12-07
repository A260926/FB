import {createHost}from './host.js';
const host=window.host=await createHost({root:document.getElementById('preview')}),status=document.getElementById('status');let version=1;
const render=()=>{host.render();document.getElementById('log').textContent=JSON.stringify(host.env.log,null,2);};
render();document.getElementById('render').onclick=render;
document.getElementById('replace').onclick=async()=>{try{await host.replace(version+1);version++;status.textContent='version '+version;}catch(e){status.textContent=e.message;}render();};
