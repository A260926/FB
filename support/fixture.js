import Glide from '../entry/entry-complete.js';
export const wait = (ms=80) => new Promise(r=>setTimeout(r,ms));
export function mouse(node,type,x,y=70){node.dispatchEvent(new MouseEvent(type,{bubbles:true,cancelable:true,clientX:x,clientY:y,buttons:type==='mouseup'?0:1,button:0}));}
export async function make(options={}){
 if(!document.querySelector('link[data-glide-style]')){const l=document.createElement('link');l.rel='stylesheet';l.href='/support/layout.css';l.dataset.glideStyle='';document.head.append(l);await new Promise((r,j)=>{l.onload=r;l.onerror=j})}
 const root=document.createElement('div');root.className='glide';
 root.innerHTML='<div class="glide__track" data-glide-el="track"><ul class="glide__slides">'+['A','B','C','D','E'].map(x=>`<li class="glide__slide" data-card="${x}">${x}</li>`).join('')+'</ul></div><div data-glide-el="controls"><button data-glide-dir="<">←</button><button data-glide-dir=">">→</button></div><div data-glide-el="controls[nav]">'+[0,1,2,3,4].map(i=>`<button data-glide-dir="=${i}">${i}</button>`).join('')+'</div>';
 document.body.append(root);
 const glide=new Glide(root,{type:'carousel',startAt:2,perView:1,gap:20,animationDuration:40,rewindDuration:40,throttle:0,touchRatio:1,dragThreshold:60,autoplay:false,keyboard:false,...options});
 const events=[];glide.on(['run','run.after','translate.jump','swipe.start','swipe.end'],()=>{});
 for(const name of ['run','run.after','translate.jump','swipe.start','swipe.end'])glide.on(name,()=>events.push({name,index:glide.index}));
 glide.mount();await wait();
 const wrapper=root.querySelector('.glide__slides'),track=root.querySelector('.glide__track');
 return {root,glide,wrapper,track,events,originals:glide._c.Html.slides,close(){glide.destroy();root.remove()}};
}
export function bounds(node){const r=node.getBoundingClientRect();return {left:r.left,right:r.right,width:r.width}}
export function tx(node){return new DOMMatrix(getComputedStyle(node).transform).m41}
