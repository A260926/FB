import MicroModal from '../src/index.js';import {markup} from './fixtures.js';
export function mountWorkbench(root){root.innerHTML=markup;MicroModal.init({disableScroll:true,portalFocus:true});
 const status=root.querySelector('#status');root.querySelector('#ask-confirm').onclick=()=>MicroModal.show('confirm',{disableScroll:true});root.querySelector('#yes').onclick=()=>{status.textContent='confirmed';MicroModal.close('confirm');};
 root.querySelector('#save').onclick=()=>{status.textContent=root.querySelector('#title').value;};
 return {MicroModal,root,show:()=>MicroModal.show('editor'),destroy:()=>{MicroModal.removeModal('confirm');MicroModal.removeModal('editor');root.replaceChildren();}};
}
