import {css,glob,extractCss} from '../src/index.js';
import * as api from '../src/index.js';
export default [
{group:'existing',name:'reuse SSR style and deduplicate existing CSS',run({check,fixture}){let host=document.createElement('section');host.innerHTML='<style id="_goober">'+fixture.css+'</style>';document.body.append(host);let style=host.firstChild;let c=css.call({target:host},{color:'red'});check(c===fixture.className,'SSR browser hash same');check(host.firstChild===style&&host.querySelectorAll('style').length===1,'reuses style node');check(style.textContent===fixture.css,'existing string dedupe');host.remove()}},
{group:'gap',name:'no session layer hydration contract',run({check}){check(typeof api.createStyleSession==='undefined','session API absent');let a=document.createElement('section'),b=document.createElement('section');document.body.append(a,b);let x=css.call({target:a},{color:'red'}),y=css.call({target:b},{color:'red'});check(x===y,'existing targets share class identity');check(a.textContent===b.textContent,'target is routing, not session namespace');a.remove();b.remove()}}
];
