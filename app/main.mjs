import {mountScene} from './scene.mjs';
import {createInspector} from './inspector.mjs';
const scene=mountScene(document.querySelector('main'));
const inspector=createInspector(scene.anchor,scene.panel);
document.querySelector('#open').onclick=()=>inspector.open();
document.querySelector('#close').onclick=()=>inspector.close();
scene.anchor.onclick=()=>inspector.open();
window.workbench={scene,inspector};
