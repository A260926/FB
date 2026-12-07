import {h} from '../vendor/preact.module.js';
import {createPortal} from '../vendor/portals.js';
export function buildWorkbenchView({layers,portalHost,onOpen,onClose}){
  return h('section',{class:'workbench'},
    h('button',{id:'open-menu',onClick:()=>onOpen(null)},'打开工具菜单'),
    ...layers.map((item,index)=>createPortal(h('article',{
      key:item.serial,id:'layer-'+item.id,class:'layer','data-layer':item.id,
      style:{left:(60+index*240)+'px',top:(160+index*45)+'px'}
    },h('strong',null,item.label),
    h('p',null,item.parentId?'逻辑父层：'+item.parentId:'页面工具菜单'),
    h('button',{'data-action':'child',onClick:()=>onOpen(item.id)},'子菜单'),
    h('button',{'data-action':'close',onClick:()=>onClose(item.id)},'关闭')),portalHost)));
}
