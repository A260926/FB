const mode=new URL(location.href).searchParams.get('mode');
window.__inputReplies=new Map();let nextInput=0;
window.nativeClick=(x,y)=>new Promise((resolve,reject)=>{const id=++nextInput;window.__inputReplies.set(id,{resolve,reject});window.nativeInput(JSON.stringify({id,x,y}));});
const groups=mode==='baseline'?['baseline']:['geometry','hit','lifecycle'];
try{const mod=await import(mode==='baseline'?'/support/baseline.mjs':'/test/live-anchor.mjs');const lines=[];
 for(const group of groups){let n=0;const check=(ok,label)=>{if(!ok)throw Error(group+': '+label);n++;};check.equal=(a,b,label)=>check(Object.is(a,b),label);check.deepEqual=(a,b,label)=>check(JSON.stringify(a)===JSON.stringify(b),label);check.near=(a,b,label)=>check(Math.abs(a-b)<1,label);
 if(typeof mod.cases?.[group]!=='function')throw Error('Missing group '+group);await mod.cases[group](check);if(n<2)throw Error('Too few assertions '+group);lines.push(group+':'+n);}
 document.querySelector('#result').textContent='BROWSER_ASSERTIONS_PASS '+lines.join(' ');document.querySelector('#result').dataset.status='pass';
}catch(e){document.querySelector('#result').textContent=e.stack||String(e);document.querySelector('#result').dataset.status='fail';}
