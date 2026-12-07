export const frame=()=>new Promise(r=>requestAnimationFrame(()=>requestAnimationFrame(r)));
export async function until(test,label='condition',ms=4000){const start=performance.now();while(!test()){if(performance.now()-start>ms)throw Error('Timed out: '+label);await frame();}}
export async function navigate(swup,url,options={}){let done=false;const off=swup.hooks.on('page:view',()=>{done=true});swup.navigate(url,options);await until(()=>done,'page:view '+url);off();await frame();}
export function scope(key){return document.querySelector(`[data-swup-scroll-scope="${key}"]`);}
export function resizeContent(height=6000){document.querySelector('#paper').style.height=height+'px';for(const el of document.querySelectorAll('[data-swup-scroll-scope] > .canvas')){el.style.width='3600px';el.style.height='3500px';}}
