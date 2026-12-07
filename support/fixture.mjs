export const frame=()=>new Promise(r=>requestAnimationFrame(()=>requestAnimationFrame(r)));
export const wait=ms=>new Promise(r=>setTimeout(r,ms));
export async function mount(){
 const input=await (await fetch('/fixtures/panel.json')).json();
 const root=document.createElement('div');root.id='panel-fixture';root.innerHTML=`<style>
 #panel-fixture{position:absolute;left:0;top:0;width:950px;height:750px;font:16px system-ui}
 #background{position:absolute;inset:0;width:950px;height:750px;background:#eee}
 #outer{position:absolute;left:80px;top:80px;width:360px;height:260px;overflow:auto;border:8px solid #555}
 #outer-content{position:relative;width:650px;height:650px}
 #inner{position:absolute;left:24px;top:24px;width:260px;height:180px;overflow:auto;border:6px solid #888}
 #inner-content{position:relative;width:600px;height:600px;background:#e0ebff}
 #target{position:absolute;left:40px;top:40px;width:120px;height:50px}
 #second{position:absolute;left:180px;top:110px;width:70px;height:35px}
 </style><button id="background">Background</button><div id="outer"><div id="outer-content"><div id="inner"><form id="inner-content"><button id="target" type="submit">${input.button}</button><button id="second" type="button">${input.second}</button></form></div></div></div>`;
 document.body.append(root);let count={target:0,trusted:0,background:0,second:0,submit:0};
 const form=root.querySelector('form');form.addEventListener('click',e=>{if(e.target.id==='target'){count.target++;if(e.isTrusted)count.trusted++;}if(e.target.id==='second')count.second++;});
 form.addEventListener('submit',e=>{e.preventDefault();count.submit++;});root.querySelector('#background').onclick=()=>count.background++;
 const replace=()=>{const old=root.querySelector('#target');const next=old.cloneNode(true);next.removeAttribute('class');next.textContent='Replacement';old.replaceWith(next);return next};
 return {root,input,count,replace,outer:root.querySelector('#outer'),inner:root.querySelector('#inner'),target:()=>root.querySelector('#target'),remove:()=>root.remove()};
}
