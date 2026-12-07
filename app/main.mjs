import {createController} from './drafts.mjs';
export const controller=createController({account:'guest'});const $=id=>document.getElementById(id);
export async function render(){const rows=await controller.list();$('drafts').replaceChildren(...rows.map(r=>{const li=document.createElement('li');li.textContent=r.localId+': '+r.body+' → '+(r.serverId||'尚未绑定');return li;}));}
$('account').onchange=async()=>{await controller.setAccount($('account').value);await render();};
$('create').onclick=async()=>{await controller.createDraft($('localId').value,$('body').value);await render();};
$('edit').onclick=async()=>{await controller.editDraft($('localId').value,$('body').value);await render();};
$('submit').onclick=async()=>{try{await controller.submit($('localId').value);$('message').textContent='已提交';}catch(e){$('message').textContent=e.message;}await render();};await render();
