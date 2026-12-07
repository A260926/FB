import {GridStack} from '../build/gridstack.js';
export {GridStack};
export async function fixture({observeContent=false}={}) {
 const data=await fetch('/demo/input.json').then(r=>r.json());
 const host=document.createElement('div');host.className='grid-stack root';document.body.append(host);
 // Hook only the public render callback so real content has an intrinsic measurable box.
 GridStack.renderCB=(el,w)=>{const box=document.createElement('div');box.className='body';box.style.height=`${data.heights[w.id]??40}px`;box.textContent=w.content??w.id;el.append(box);};
 const children=structuredClone(data.children);
 children[0].subGridOpts.observeContent=observeContent;
 const grid=GridStack.addGrid(host,{...data.options,observeContent,children});
 const panel=grid.engine.nodes.find(n=>n.id==='panel');
 const sub=panel.subGrid;
 const leaf=sub.engine.nodes.find(n=>n.id==='leaf');
 const cap=grid.engine.nodes.find(n=>n.id==='cap');
 const tail=grid.engine.nodes.find(n=>n.id==='tail');
 return {grid,sub,panel,leaf,cap,tail,host,box:n=>n.el.querySelector('.body'),cleanup:()=>grid.destroy()};
}
export const frames=async(n=4)=>{for(let i=0;i<n;i++)await new Promise(requestAnimationFrame);};
export const snapshot=f=>Object.fromEntries(['panel','leaf','tail','cap'].map(k=>[k,{x:f[k].x,y:f[k].y,w:f[k].w,h:f[k].h,soft:f[k].sizeToContent}]));
