import {fixture} from './fixtures.mjs';
export const cases={async baseline(check){
 const s=fixture();s.manager.add(new Hammer.Pan({threshold:1}));const events=[];
 s.manager.on('panstart panmove panend',ev=>{events.push(ev.type);s.box.style.transform=`translate(${ev.deltaX}px,${ev.deltaY}px)`;});
 s.send('pointerdown',11,20,20);s.send('pointermove',11,40,20,window);s.send('pointermove',11,60,20,window);s.send('pointerup',11,60,20,window);
 check(events.includes('panstart')&&events.includes('panend'),'DOM pointer input reaches pan lifecycle');
 check(s.box.style.transform==='translate(40px, 0px)','real event callback updates displayed DOM');
 check(s.manager.input.store.length===0,'pointer store drained after up');s.cleanup();
 const p=fixture();p.manager.add(new Hammer.Pinch({threshold:0}));const scales=[];
 p.manager.on('pinch',ev=>scales.push(ev.scale));p.send('pointerdown',2,10,20);p.send('pointerdown',3,30,20);p.send('pointermove',3,50,20,window);
 check(scales.length===1&&scales[0]===2,'production computeInputData and Pinch agree on scale');
 p.send('pointerup',2,10,20,window);p.send('pointerup',3,50,20,window);
 check(p.manager.input.store.length===0,'two contacts released');
 check(p.manager.session.prevInput.maxPointers===2,'session retained real maximum pointer count');p.cleanup();
}};
