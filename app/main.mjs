import {mountScene} from './scene.mjs';
import {createInspector} from './inspector.mjs';
import {createRevealController} from './reveal.mjs';
const scene=mountScene(document.querySelector('main'));
const inspector=createInspector(scene.anchor,scene.panel);
const reveal=createRevealController({inspector,containers:scene.containers});
document.querySelector('#open').onclick=()=>inspector.open();
document.querySelector('#close').onclick=()=>inspector.close();
document.querySelector('#reveal').onclick=async()=>{
  if(!inspector.opened)await inspector.open();
  const result=await reveal.reveal();
  document.querySelector('#reveal-status').textContent=`显露结果：${result.status}`;
};
scene.anchor.onclick=()=>inspector.open();
window.workbench={scene,inspector,reveal};
