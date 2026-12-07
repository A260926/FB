import {render} from '../vendor/preact.module.js';
import {createLayerStore} from './store.mjs';
import {buildWorkbenchView} from './view.mjs';
export function mountWorkbench(root,portalHost){
  const store=createLayerStore();let next=0;
  const open=parentId=>store.open({id:'menu-'+(++next),parentId,label:parentId?'更多操作':'工具菜单'});
  const draw=()=>render(buildWorkbenchView({layers:store.snapshot(),portalHost,onOpen:open,onClose:store.close}),root);
  const unsubscribe=store.subscribe(draw);draw();
  return {store,open,close:store.close,destroy(){unsubscribe();store.destroy();render(null,root);}};
}
