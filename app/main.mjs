import {mountWorkbench} from './workbench.mjs';
window.workbench=mountWorkbench(document.querySelector('main'),document.querySelector('#portals'));
document.querySelector('#other').onclick=()=>{document.querySelector('#native-log').textContent+='other app click\n';};
