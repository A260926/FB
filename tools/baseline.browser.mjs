export default async function({rig,check}){
  const {inner,outer}=rig.board;
  rig.reset();const hook=MobileDragDrop.scrollBehaviourDragImageTranslateOverride;
  const p=rig.point(100,10);let translated=0;
  hook({},p,rig.board.items,()=>translated++);rig.tick();
  const moved=inner.scrollTop;
  const expected=Math.round((75-(10-inner.clientTop))**3/75**2);
  check(moved===expected,'single container bottom edge consumes existing cubic velocity');
  check(outer.scrollTop===0&&translated===1,'single container callback and untouched outer');
  hook(undefined,undefined,undefined,()=>{});rig.tick();
  inner.scrollTop=inner.scrollHeight-inner.clientHeight;
  hook({},rig.point(100,10),rig.board.items,()=>translated++);rig.tick();
  check(outer.scrollTop===0,'existing hook stops at exhausted inner');
  hook(undefined,undefined,undefined,()=>{});
  rig.reset();rig.start({x:160,y:225});rig.iterate();rig.end();
  const types=rig.board.events.map(e=>e.type);
  check(types.includes('dragstart')&&types.includes('dragenter')&&types.includes('dragover'),'touch to real polyfill drag event chain');
  check(types.filter(t=>t==='drop').length===1&&types.filter(t=>t==='dragend').length===1,'one drop and one dragend');
  check(rig.snapshot().intervals===0,'controller interval cleaned after accepted drop');
  return {tag:'BASELINE_DRAG_SCROLL',singleDelta:moved,dropCount:types.filter(t=>t==='drop').length,events:types};
}
