import {make,wait,mouse,bounds,tx} from './fixture.js';
export async function run(check){
 for(const direction of ['ltr','rtl']){
  const f=await make({direction,keyboard:true,animationDuration:0,rewindDuration:0});const {glide:g,root,wrapper,track,originals}=f;
  check(originals.length===5 && wrapper.children.length>5,direction+'/real-clones');
  check(root.classList.contains('glide--'+direction),direction+'/direction-class');
  const p=bounds(originals[2]),v=bounds(track);
  check(Math.abs(p.left-v.left)<1 && Math.abs(p.width-v.width)<1,direction+'/selected-card-in-viewport');
  g.go('>');await wait();check(g.index===3,direction+'/api-logical-forward');
  document.dispatchEvent(new KeyboardEvent('keyup',{code:'ArrowRight',bubbles:true}));await wait();
  check(g.index===(direction==='ltr'?4:2),direction+'/keyboard-physical-right');
  g.go('=2');await wait();const before=tx(wrapper),x=bounds(track).left+280;
  mouse(wrapper,'mousedown',x);mouse(wrapper,'mousemove',x+100);await wait(10);
  console.log('DRAG_OBSERVED',direction,JSON.stringify({before,after:tx(wrapper),inline:wrapper.style.transform,disabled:g.disabled,offset:g._c.Move.offset,ratio:g.settings.touchRatio,x}));
  check(g._c.Move.offset===100 && Math.abs(tx(wrapper)-before-(direction==='ltr'?120:100))<1,direction+'/existing-pointer-offset-and-dom-displacement');
  mouse(wrapper,'mouseup',x+100);await wait();
  check(g.index===(direction==='ltr'?1:3),direction+'/release-selects-logical-neighbor');
  g.go('=4');await wait();g.go('>');await wait();
  check(g.index===0 && f.events.some(e=>e.name==='translate.jump'),direction+'/clone-wrap-real-jump');
  console.log('BASELINE_'+direction.toUpperCase()+'_DOM_INPUT_CLONE_ASSERTED');f.close();
 }
 const f=await make({type:'slider',direction:'rtl',startAt:0,rewind:false});
 console.log('OBSERVED_RTL_BOUNDARY_DISABLED',JSON.stringify([...f.root.querySelectorAll('[data-glide-el="controls"] button')].map(b=>({dir:b.dataset.glideDir,disabledClass:b.classList.contains('glide__arrow--disabled')}))));
 f.close();console.log('BASELINE_REAL_GLIDE_DOM_PASS');
}
