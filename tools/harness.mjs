let cases=0,assertions=0;const groups=[];let seq=0;const pending=new Map();
window.__inputDone=(id,error)=>{const p=pending.get(id);pending.delete(id);error?p.reject(Error(error)):p.resolve();};
export const input=(method,params)=>new Promise((resolve,reject)=>{const id=++seq;pending.set(id,{resolve,reject});window.browserInput(JSON.stringify({id,method,params}));});
let mouseButtons=0;
export const mouse=(type,x,y)=>{
  if(type==='mousePressed')mouseButtons=1;
  if(type==='mouseReleased')mouseButtons=0;
  return input('Input.dispatchMouseEvent',{type,x,y,button:type==='mouseMoved'?'none':'left',buttons:mouseButtons,clickCount:1});
};
export const frame=()=>new Promise(resolve=>requestAnimationFrame(()=>resolve()));
export const equal=(a,b,message='equality')=>{assertions++;if(JSON.stringify(a)!==JSON.stringify(b))throw Error(`${message}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`);};
export const check=(condition,message='condition')=>{assertions++;if(!condition)throw Error(message);};
export const near=(a,b,message='near')=>check(Math.abs(a-b)<=1,`${message}: ${a} != ${b}`);
export async function scenario(name,fn){const before=assertions;await fn({check,equal,near,frame,mouse,input});if(assertions===before)throw Error(`No assertions: ${name}`);cases++;groups.push(name);}
export async function suite(id,fn){try{await fn();if(!cases||!assertions)throw Error('Empty suite');window.__result={ok:true,suite:id,cases,assertions,groups,skipped:0};}catch(e){window.__result={ok:false,suite:id,cases,assertions,groups,error:String(e.stack||e)};}}
window.addEventListener('error',e=>{window.__result={ok:false,error:String(e.error||e.message)};});
window.addEventListener('unhandledrejection',e=>{window.__result={ok:false,error:String(e.reason?.stack||e.reason)};});
