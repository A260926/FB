import morphdom from '../src/index.js';
function setup(){const root=document.createElement('main');root.innerHTML='<section id="old"><x-state id="keep"><input id="field" value="same"></x-state></section><section id="dest"></section>';document.body.append(root);return root}
let connected=0,disconnected=0,moved=0;
customElements.define('x-state',class extends HTMLElement{connectedCallback(){connected++}disconnectedCallback(){disconnected++}connectedMoveCallback(){moved++}});
export default [
{group:'existing',name:'keyed reuse with attribute update',run({check}){let root=setup(),old=root.querySelector('#keep');morphdom(root,'<main><section id="old"></section><section id="dest"><x-state id="keep" data-v="2"><input id="field" value="same"></x-state></section></main>');check(root.querySelector('#keep')===old,'existing identity');check(old.parentNode.id==='dest'&&old.dataset.v==='2','normal morph');root.remove()}},
{group:'gap',name:'identity alone does not preserve connection',run({check}){let root=setup(),old=root.querySelector('#keep');connected=disconnected=moved=0;old.querySelector('input').focus();morphdom(root,'<main><section id="dest"><x-state id="keep"><input id="field" value="same"></x-state></section></main>');check(root.querySelector('#keep')===old,'reuses same object');check(disconnected>0&&connected>0,'observed reconnect gap');check(typeof Element.prototype.moveBefore==='function','browser supports native state-preserving moves');console.log('GAP reconnect',connected,disconnected);root.remove()}}
];
