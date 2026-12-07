async function runLinkedSplitTests(_L,check){
 console.error('BROWSER_BASELINE_ENTER');
 const view=window,panels=view.panels;
 check('demo',Array.isArray(panels)&&panels.length===2,'real demo exposes two SplitPanels');
 const [a,b]=panels,flush=()=>view.L.MessageLoop.flush();flush();
 check('demo',a instanceof view.L.SplitPanel&&b instanceof view.L.SplitPanel,'real production SplitPanels');
 const rect=w=>w.node.getBoundingClientRect();
 const close=(x,y)=>Math.abs(x-y)<0.5;
 for(const panel of panels){
  check('geometry',panel.widgets.length===2,'two real child widgets');
  check('geometry',close(rect(panel).width,600),'panel width is 600 from real DOM');
  const first=rect(panel.widgets[0]),second=rect(panel.widgets[1]);
  check('geometry',first.width>100&&second.width>100&&first.height>0,'visible child geometry');
  check('geometry',close(second.left-first.right,4),'real handle spacing');
  check('geometry',close(first.width+second.width+4,600),'real widths fill panel');
 }
 check('geometry',close(rect(b).left-rect(a).left,50),'demo parent offsets differ by 50');
 const oldA=rect(a.widgets[0]).width,oldB=rect(b.widgets[0]).width;
 let moved=0;a.handleMoved.connect(()=>moved++);
 const handle=a.layout.handles[0],h=handle.getBoundingClientRect();
 const x=h.left+1,y=h.top+h.height/2;
 const event=(type,cx,buttons)=>new view.PointerEvent(type,{bubbles:true,cancelable:true,button:0,buttons,pointerId:1,isPrimary:true,clientX:cx,clientY:y});
 console.error('BROWSER_BEFORE_DRAG');
 handle.dispatchEvent(event('pointerdown',x,1));
 view.document.dispatchEvent(event('pointermove',x+50,1));
 view.document.dispatchEvent(event('pointerup',x+50,0));flush();
 check('handle',close(rect(a.widgets[0]).width,oldA+50),'ordinary real pointer drag resized first child');
 check('handle',close(rect(b.widgets[0]).width,oldB),'unlinked second panel unchanged');
 check('handle',moved===1,'existing handleMoved signal emitted once');
 check('handle',a.layout.handles[0].getBoundingClientRect().left>h.left+49,'real handle moved');
 console.error('BROWSER_AFTER_DRAG');

}
