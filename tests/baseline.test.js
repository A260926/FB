import {h,text,patch} from '../vendor/superfine/index.js';
import {mountLegacy,fixture} from '../app/tree.js';
export async function run(check){
 const host=document.createElement('main');document.body.append(host);
 const app=mountLegacy(host);const doc=host.querySelector('[data-node="docs"]'),assets=host.querySelector('[data-node="assets"]');
 check(host.querySelectorAll('[data-node]').length===4,'initial recursive fixture has four nodes');
 const before=app.counts.assets;host.querySelector('[data-toggle="docs"]').click();
 check(!host.querySelector('[data-node="draft"]'),'click collapses child');
 check(app.counts.assets===before+1,'legacy redraw also renders sibling');
 const next=fixture();next.children.reverse();app.update(next);
 check(host.querySelector('[data-node="docs"]')===doc,'keyed docs identity retained');
 check(host.querySelector('[data-node="assets"]')===assets,'keyed assets identity retained');
 check(host.querySelector('[data-children="root"]').firstElementChild===assets,'keyed order reversed');
 app.unmount();check(host.childNodes.length===0,'legacy unmount clears host');
 let el=document.createElement('div');host.append(el);let clicks=0;
 el=patch(el,h('div',{},[h('button',{onclick:()=>clicks++},text('go'))]));el.firstChild.click();
 check(clicks===1,'upstream event listener dispatches');
 el=patch(el,h('article',{},text('new-root')));check(el.tagName==='ARTICLE'&&el.textContent==='new-root','patch replaces root');
 host.remove();
}
