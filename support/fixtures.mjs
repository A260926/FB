import ReactiveElement from '../src/core/ReactiveElement.js';
import DarkModeMixin from '../src/base/DarkModeMixin.js';
import {template} from '../src/core/internal.js';
export const tick=async()=>{for(let i=0;i<4;i++){await Promise.resolve();await new Promise(r=>setTimeout(r,0));}};
export class ThemeSample extends DarkModeMixin(ReactiveElement){
 get [template](){const t=document.createElement('template');t.innerHTML='<style>:host{display:block}.sample{color:var(--accent,rgb(0,128,0))}</style><span class="sample">component</span>';return t;}
}
customElements.define('theme-sample',ThemeSample);
export function scene({veilBackground}={}){
 const outside=document.createElement('style');outside.textContent='.sample{color:red}';document.head.append(outside);
 const host=document.createElement('div');host.style.cssText='background:rgb(0,0,0);--accent:rgb(0,128,0)';
 const root=host.attachShadow({mode:'open'});root.innerHTML='<section id="veil" style="background:rgba(255,255,255,.75)"><slot name="a"></slot></section><section style="background:white"><slot name="b"></slot></section>';
 if(veilBackground) root.querySelector('#veil').style.background=veilBackground;
 const sample=new ThemeSample();sample.slot='a';host.append(sample);document.body.append(host);
 return {host,root,sample,veil:root.querySelector('#veil'),cleanup(){host.remove();outside.remove();}};
}
