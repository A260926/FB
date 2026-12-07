import {fixture} from './fixtures.mjs';
export const cases={async baseline(check){
 const s=fixture(),seen={got:0,lost:0,captured:false,outside:false,pan:0};
 s.manager.add(new Hammer.Pan({threshold:1}));s.manager.on('panstart',()=>seen.pan++);
 // This application listener demonstrates the browser API; upstream Hammer itself does not acquire capture.
 s.el.addEventListener('pointerdown',e=>{s.el.setPointerCapture(e.pointerId);seen.captured=s.el.hasPointerCapture(e.pointerId);});
 s.el.addEventListener('gotpointercapture',()=>seen.got++);s.el.addEventListener('lostpointercapture',()=>seen.lost++);
 s.el.addEventListener('pointermove',e=>{if(e.clientX>120&&e.target===s.el)seen.outside=true;});
 const finished=new Promise(resolve=>s.el.addEventListener('pointerup',()=>setTimeout(resolve,25),{once:true}));
 globalThis.nativeReady=true;await finished;
 check(seen.captured&&seen.got===1,'native active pointer acquired capture');
 check(seen.outside,'native captured pointer routed outside element');
 check(seen.pan===1,'captured native browser stream entered real Hammer pan');
 check(seen.lost===1,'native up released capture once');s.cleanup();
}};
