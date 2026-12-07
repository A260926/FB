import {mount,key} from '/app/workbench.js';
export async function run(check){const host=document.createElement('div');document.body.append(host);const w=mount(host);w.left.focus();
check('normal',w.registry.isEnabled('edit:mark'),true,'initial enabled');key(w.left,'K');check('normal',w.calls.length,1,'real keyboard command');
w.setReadonly(true);check('state',w.registry.isEnabled('edit:mark'),false,'predicate observes readonly');check('state',host.querySelector('#run').disabled,true,'button notification');
w.setReadonly(false);key(w.left,'K');check('normal',w.calls.length,2,'restored command');check('state',w.calls[1].args._luminoEvent.type,'keybinding','keyboard argument forwarding');w.dispose();host.remove();}
