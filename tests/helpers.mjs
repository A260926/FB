export function assert(v,m){if(!v)throw new Error(m);}
export const rect=id=>document.querySelector('[data-id="'+id+'"]').getBoundingClientRect();
export function mouse(type,x,y,target=document){target.dispatchEvent(new MouseEvent(type,{clientX:x,clientY:y,button:0,buttons:type==='mouseup'?0:1,bubbles:true,cancelable:true,view:window}));}
export async function begin(id,fx=.35,fy=.4){const el=document.querySelector('[data-id="'+id+'"]'),r=el.getBoundingClientRect();const p={x:r.left+r.width*fx,y:r.top+r.height*fy,fx,fy};mouse('mousedown',p.x,p.y,el);mouse('mousemove',p.x+3,p.y+3);await sleep(90);mouse('mousemove',p.x+4,p.y+4);await sleep(90);return {...p,x:p.x+4,y:p.y+4};}
export async function move(p,x,y){const ox=p.x,oy=p.y;for(let i=1;i<=6;i++){mouse('mousemove',ox+(x-ox)*i/6,oy+(y-oy)*i/6);await sleep(35);}p.x=x;p.y=y;await sleep(110);}
export async function end(p){mouse('mouseup',p.x,p.y);await sleep(100);}
export function witness(p){const g=Sortable.ghost;if(!g)return {ghost:false};const r=g.getBoundingClientRect();return {ghost:true,pointer:{x:p.x,y:p.y},grab:{x:r.left+r.width*p.fx,y:r.top+r.height*p.fy},error:{x:r.left+r.width*p.fx-p.x,y:r.top+r.height*p.fy-p.y},rect:{left:r.left,top:r.top,width:r.width,height:r.height}};}
