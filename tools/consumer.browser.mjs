// Fixed future consumer. This contains assertions, not a scroll implementation.
export default async function({rig,check}){
  const {inner,outer}=rig.board;
  check(typeof MobileDragDrop.createScrollChainOverride==='function','new public factory exists');
  rig.reset('chain');
  inner.scrollTop=inner.scrollHeight-inner.clientHeight-3;
  const before=rig.snapshot();const p=rig.point(120,10);
  rig.start(p);rig.tick();
  check(inner.scrollTop-before.inner.y===3,'inner consumes exactly remaining three pixels');
  check(outer.scrollTop-before.outer.y===13,'outer consumes thirteen residual pixels of sixteen');
  rig.end();rig.tick(2);
  check(rig.snapshot().pendingFrames===0,'ending touch leaves no auto scroll frame');
  check(rig.board.events.filter(e=>e.type==='drop').length===1,'one real drop');
  const relay=rig.snapshot();
  rig.reset('chain');
  inner.scrollTop=inner.scrollHeight-inner.clientHeight-3;
  inner.scrollLeft=inner.scrollWidth-inner.clientWidth-5;
  inner.style.overscrollBehaviorY='contain';
  const beforeBoth=rig.snapshot();rig.start(rig.point(10,10));rig.tick();
  check(inner.scrollTop-beforeBoth.inner.y===3&&outer.scrollTop===0,'y barrier consumes own three but blocks residual');
  check(inner.scrollLeft-beforeBoth.inner.x===5&&outer.scrollLeft===11,'x remains independent of y barrier');
  rig.end();
  rig.reset('chain');
  const pagePoint={x:500,y:790};rig.start(pagePoint);rig.tick();
  check(scrollY===16,'document consumes a single sixteen pixel budget');
  rig.tick(2);
  const ghost=document.querySelector('.dnd-poly-drag-image');
  check(ghost!==null,'real production drag image exists');
  const rect=ghost.getBoundingClientRect();
  check(Math.abs(rect.left+30-pagePoint.x)<=1&&Math.abs(rect.top+30-pagePoint.y)<=1,'grab point stays at fixed client touch after page scroll');
  rig.end();
  const drops=rig.board.events.filter(e=>e.type==='drop');
  check(drops.length===1&&drops[0].target==='page','stationary client point drops on actual page zone');
  rig.tick(2);check(rig.snapshot().pendingFrames===0,'page gesture releases scroll tasks');
  return {tag:'SCROLL_CHAIN_CONSUMER',relay,page:rig.snapshot()};
}
