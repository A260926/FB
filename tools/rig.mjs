import {mountBoard} from '../app/board.mjs';
// Only scheduling is controlled. DOM, layout, hit-testing, scrolling and TouchEvent are Chrome's.
let next=0;const frames=new Map(),intervals=new Map();
window.requestAnimationFrame=fn=>{frames.set(++next,fn);return next;};
window.cancelAnimationFrame=id=>frames.delete(id);
window.setInterval=fn=>{intervals.set(++next,fn);return next;};
window.clearInterval=id=>intervals.delete(id);
let timestamp=0;
export async function createRig(){
  const board=await mountBoard(document.querySelector('#app'));
  let active=null;
  function iterate(){for(const fn of [...intervals.values()])fn();}
  function tick(count=1){for(let i=0;i<count;i++){timestamp+=16;const pending=[...frames.values()];frames.clear();for(const fn of pending)fn(timestamp);iterate();}}
  function touch(type,target,x,y){const t=new Touch({identifier:7,target,clientX:x,clientY:y,pageX:x+scrollX,pageY:y+scrollY,screenX:x,screenY:y});const alive=!['touchend','touchcancel'].includes(type);target.dispatchEvent(new TouchEvent(type,{bubbles:true,cancelable:true,touches:alive?[t]:[],targetTouches:alive?[t]:[],changedTouches:[t]}));}
  function start(point){const source=board.root.querySelector('#palette');const r=source.getBoundingClientRect();active={target:source,x:point.x,y:point.y};touch('touchstart',source,r.left+30,r.top+30);touch('touchmove',source,r.left+32,r.top+32);touch('touchmove',source,point.x,point.y);iterate();touch('touchmove',source,point.x,point.y);}
  function move(point){if(!active)throw Error('no active drag');active.x=point.x;active.y=point.y;touch('touchmove',active.target,point.x,point.y);iterate();touch('touchmove',active.target,point.x,point.y);}
  function end(){if(active){touch('touchend',active.target,active.x,active.y);iterate();active=null;}}
  function reset(mode='single'){
    end();frames.clear();window.scrollTo(0,0);board.inner.scrollTop=0;board.inner.scrollLeft=0;board.outer.scrollTop=0;board.outer.scrollLeft=0;
    board.inner.style.overscrollBehavior='auto';board.outer.style.overscrollBehavior='auto';board.events.length=0;return board.setMode(mode);
  }
  function point(dx=10,dy=10){const r=board.inner.getBoundingClientRect();return{x:r.left+board.inner.clientLeft+board.inner.clientWidth-dx,y:r.top+board.inner.clientTop+board.inner.clientHeight-dy};}
  function snapshot(){return {inner:{x:board.inner.scrollLeft,y:board.inner.scrollTop},outer:{x:board.outer.scrollLeft,y:board.outer.scrollTop},page:{x:scrollX,y:scrollY},events:structuredClone(board.events),pendingFrames:frames.size,intervals:intervals.size};}
  return {board,reset,start,move,end,tick,iterate,point,snapshot,frames};
}
