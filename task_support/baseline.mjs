import {fixture,frames,snapshot} from '../demo/fixture.mjs';
export async function measure_tree(c) {
 const f=await fixture();
 try {
  await frames(18);
  console.log('INITIAL',JSON.stringify(snapshot(f)));
  c.check(f.leaf.h===1 && f.panel.h===2 && f.tail.y===2,'initial nested geometry');
  f.box(f.leaf).style.height='160px';await frames(6);
  console.log('AFTER_CONTENT_CHANGE',JSON.stringify(snapshot(f)));
  c.check(f.box(f.leaf).getBoundingClientRect().height===160,'real intrinsic content height changed before explicit measurement');
  f.sub.resizeToContent(f.leaf.el);await frames(4);
  c.check(f.leaf.h===4,'production leaf natural box measurement');
  c.check(f.panel.h===5,'sub-grid row count propagates to parent sizeToContent');
  c.check(f.tail.y===5,'engine collision chain pushes root sibling');
  const a=f.panel.el.getBoundingClientRect(),b=f.tail.el.getBoundingClientRect();
  c.check(a.height===200 && b.top>=a.bottom,'browser geometry agrees with engine');
  f.box(f.leaf).style.height='40px';f.sub.resizeToContent(f.leaf.el);await frames(4);
  c.check(f.leaf.h===1 && f.panel.h===2 && f.tail.y===2,'shrink repacks nested and root grids');
  console.log('OBS_TREE',JSON.stringify(snapshot(f)));
 }finally{f.cleanup();}
}
export async function softcap_resize(c) {
 const f=await fixture();
 try {
  await frames(6);f.box(f.cap).style.height='200px';f.grid.resizeToContent(f.cap.el);await frames(4);
  c.check(f.cap.h===2,'numeric sizeToContent caps natural 200px at two rows');
  c.check(f.cap.sizeToContent===2,'content measurement preserves numeric soft limit');
  c.check(f.cap.el.classList.contains('size-to-content-max'),'capped overflow class');
  const r=f.cap.el.querySelector('.ui-resizable-s').getBoundingClientRect();
  c.check(r.width>0 && r.height>0,'real south resize handle visible');
  const x=r.x+r.width/2,y=r.y+r.height/2;
  let starts=0,stops=0;f.grid.on('resizestart',()=>starts++).on('resizestop',()=>stops++);
  await c.mouse({type:'mouseMoved',x,y});await c.mouse({type:'mousePressed',x,y,button:'left',buttons:1,clickCount:1});
  await c.mouse({type:'mouseMoved',x,y:y+45,button:'left',buttons:1});await frames(3);
  await c.mouse({type:'mouseReleased',x,y:y+45,button:'left',buttons:0,clickCount:1});await frames(6);
  c.check(starts===1 && stops===1,'trusted pointer enters and exits production resize lifecycle');
  c.check(f.cap.h===3 && f.cap.sizeToContent===3,'resizestop commits new numeric soft limit before content remeasure');
  c.check(f.cap.el.getBoundingClientRect().height===120,'real resized geometry matches three rows');
  console.log('OBS_SOFTCAP',JSON.stringify(snapshot(f)));
 }finally{f.cleanup();}
}
export async function stability_cleanup(c) {
 const f=await fixture();let observer;
 try {
  await frames(6);let reports=[];
  observer=new ResizeObserver(entries=>reports.push(...entries.map(e=>e.contentRect.height)));observer.observe(f.box(f.leaf));
  await frames(3);f.box(f.leaf).style.height='120px';await frames(6);
  c.check(reports.includes(120),'native ResizeObserver observes actual intrinsic leaf content height');
  f.sub.resizeToContent(f.leaf.el);await frames(5);
  c.check(f.panel.h===4 && f.tail.y===4,'root agrees with measured leaf');
  let changes=0;f.grid.on('change',()=>changes++);const before=JSON.stringify(snapshot(f));
  for(let i=0;i<4;i++)f.sub.resizeToContent(f.leaf.el);
  await frames(8);
  c.check(before===JSON.stringify(snapshot(f)),'stable measurements keep layout');
  c.check(changes===0,'stable production remeasure emits no change');
  observer.disconnect();observer=undefined;f.cleanup();await frames(4);
  c.check(!f.host.isConnected,'destroy detaches actual root');
  console.log('OBS_STABILITY',JSON.stringify({nativeReports:reports,stableChanges:changes}));
 }finally{observer?.disconnect();if(f.host.isConnected)f.cleanup();}
}
