(async()=>{
 const lines=[];let count=0;
 function check(ok,message){if(!ok)throw Error(message);count++;lines.push('PASS '+message);}
 const wait=ms=>new Promise(r=>setTimeout(r,ms));
 const byId=id=>document.getElementById(id);
 const directItemIds=ul=>[...ul.children].filter(el=>el.nodeType===1&&el.matches('.item')).map(el=>el.id).join(',');
 const countId=id=>[...document.querySelectorAll('[id]')].filter(el=>el.id===id).length;
 try{
  const {Sortable,Sensors,Draggable}=appRequire('/src/index.js');
  check(Boolean(Sensors.KeyboardSensor)&&typeof Sensors.KeyboardSensor==='function','KeyboardSensor is exported as a constructor');

  /* ===================== Existing mouse regression ===================== */
  const fixture=document.getElementById('fixture');
  fixture.innerHTML='<ul id="left"><li class="item" id="a"><button class="handle">A</button></li><li class="item" id="b"><button class="handle">B</button></li></ul><ul id="right"><li class="item" id="c"><button class="handle">C</button></li></ul>';
  const left=document.getElementById('left'),right=document.getElementById('right'),a=document.getElementById('a'),b=document.getElementById('b');
  const handle=a.querySelector('button');let business=0;handle.addEventListener('click',()=>business++);
  const sortable=new Sortable([left,right],{draggable:'.item',handle:'.handle',delay:0,distance:0,exclude:{plugins:[Draggable.Plugins.Mirror,Draggable.Plugins.Scrollable]}});
  const events=[];for(const type of ['sortable:start','sortable:sort','sortable:sorted','sortable:stop'])sortable.on(type,e=>events.push({type,e}));
  let reject=false;sortable.on('sortable:sort',e=>{if(reject)e.cancel();});
  function mouse(target,type){const r=target.getBoundingClientRect();target.dispatchEvent(new MouseEvent(type,{bubbles:true,cancelable:true,button:0,clientX:r.x+r.width/2,clientY:r.y+r.height/2}));}
  mouse(handle,'mousedown');await wait(25);
  check(sortable.dragging&&sortable.originalSource===a&&sortable.source!==a,'mouse starts existing clone preview');
  mouse(b,'mousemove');await wait(20);mouse(b,'mouseup');await wait(20);
  check([...left.children].map(e=>e.id).join(',')==='b,a','mouse sort commits expected order');
  check(left.lastElementChild===a&&a.querySelector('button')===handle,'mouse commit keeps original subtree identity');
  handle.click();check(business===1,'business listener survives mouse commit');
  check(events.filter(e=>e.type==='sortable:start').length===1&&events.filter(e=>e.type==='sortable:stop').length===1,'mouse start and stop occur once');
  reject=true;mouse(handle,'mousedown');await wait(25);mouse(b,'mousemove');await wait(20);mouse(b,'mouseup');await wait(20);
  check([...left.children].map(e=>e.id).join(',')==='b,a','cancelled sort candidate preserves order');
  reject=false;mouse(handle,'mousedown');await wait(25);mouse(right,'mousemove');await wait(20);mouse(right,'mouseup');await wait(20);
  check(a.parentNode===right&&right.lastElementChild===a,'mouse moves original into another container');
  sortable.destroy();
  check(events.filter(e=>e.type==='sortable:start').length===3&&events.filter(e=>e.type==='sortable:stop').length===3,'mouse regression sessions each start/stop once');

  /* ===================== Keyboard fixtures ===================== */
  fixture.insertAdjacentHTML('beforeend',`
  <div id="kb-zone">
    <div class="kb-row" style="display:flex;gap:24px;align-items:flex-start">
      <ul id="kb-a" class="kb-list" style="min-width:150px;min-height:110px;border:1px solid #aaa;padding:12px;list-style:none">
        <li class="item kb-item" id="k1" style="padding:6px;border:1px solid #ddd;margin-bottom:6px"><button type="button" class="handle kb-handle">K1</button></li>
        <li class="item kb-item" id="k2" style="padding:6px;border:1px solid #ddd;margin-bottom:6px"><button type="button" class="handle kb-handle">K2</button> <input class="kb-input" value="keep-me" aria-label="K2 input" style="width:80px"/> <span class="kb-ce" contenteditable="true" style="display:inline-block;min-width:24px">ce</span></li>
        <li class="item kb-item" id="k3" style="padding:6px;border:1px solid #ddd;margin-bottom:6px"><button type="button" class="handle kb-handle">K3</button></li>
        <li class="item kb-item" id="k4" style="padding:6px;border:1px solid #ddd"><button type="button" class="handle kb-handle">K4</button></li>
      </ul>
      <ul id="kb-b" class="kb-list" style="min-width:150px;min-height:110px;border:1px solid #aaa;padding:12px;list-style:none">
        <li class="item kb-item" id="m1" style="padding:6px;border:1px solid #ddd;margin-bottom:6px"><button type="button" class="handle kb-handle">M1</button></li>
        <li class="item kb-item" id="m2" style="padding:6px;border:1px solid #ddd;margin-bottom:6px"><button type="button" class="handle kb-handle">M2</button></li>
        <li class="item kb-item" id="m3" style="padding:6px;border:1px solid #ddd"><button type="button" class="handle kb-handle">M3</button></li>
      </ul>
      <ul id="kb-empty" class="kb-list" style="min-width:120px;min-height:110px;border:1px dashed #999;padding:12px;list-style:none"></ul>
      <ul id="kb-short" class="kb-list" style="min-width:120px;min-height:110px;border:1px solid #aaa;padding:12px;list-style:none">
        <li class="item kb-item" id="s1" style="padding:6px;border:1px solid #ddd"><button type="button" class="handle kb-handle">S1</button></li>
      </ul>
    </div>
    <div id="kb-editable" style="margin:12px 0;display:flex;gap:12px;align-items:center">
      <input id="kb-standalone-input" value="type-here"/>
      <textarea id="kb-textarea" rows="2" cols="10">ta</textarea>
      <select id="kb-select"><option>A</option><option>B</option></select>
      <div id="kb-contenteditable" contenteditable="true" style="border:1px solid #ccc;padding:4px">edit me</div>
    </div>
    <ul id="kb-bare" class="kb-list" style="min-width:150px;border:1px solid #aaa;padding:12px;list-style:none">
      <li class="item kb-item" id="p1" tabindex="0" style="padding:6px;border:1px solid #ddd;margin-bottom:6px"><button type="button" class="handle kb-handle">P1</button></li>
      <li class="item kb-item" id="p2" tabindex="0" style="padding:6px;border:1px solid #ddd"><button type="button" class="handle kb-handle">P2</button></li>
    </ul>
    <ul id="kb-re-list" class="kb-list" style="min-width:150px;border:1px solid #aaa;padding:12px;list-style:none;margin-top:12px">
      <li class="item kb-item" id="r1" style="padding:6px;border:1px solid #ddd;margin-bottom:6px"><button type="button" class="handle kb-handle">R1</button></li>
      <li class="item kb-item" id="r2" style="padding:6px;border:1px solid #ddd;margin-bottom:6px"><button type="button" class="handle kb-handle">R2</button></li>
      <li class="item kb-item" id="r3" style="padding:6px;border:1px solid #ddd"><button type="button" class="handle kb-handle">R3</button></li>
    </ul>
    <ul id="kb-destroy-list" class="kb-list" style="min-width:150px;border:1px solid #aaa;padding:12px;list-style:none;margin-top:12px">
      <li class="item kb-item" id="d1" style="padding:6px;border:1px solid #ddd;margin-bottom:6px"><button type="button" class="handle kb-handle">D1</button></li>
      <li class="item kb-item" id="d2" style="padding:6px;border:1px solid #ddd"><button type="button" class="handle kb-handle">D2</button></li>
    </ul>
    <ul id="kb-full" class="kb-list" style="min-width:150px;border:1px solid #aaa;padding:12px;list-style:none;margin-top:12px">
      <li class="item kb-item" id="f1" style="padding:6px;border:1px solid #ddd;margin-bottom:6px"><button type="button" class="handle kb-handle">F1</button></li>
      <li class="item kb-item" id="f2" style="padding:6px;border:1px solid #ddd"><button type="button" class="handle kb-handle">F2</button></li>
    </ul>
  </div>`);

  const kbA=byId('kb-a'),kbB=byId('kb-b'),kbEmpty=byId('kb-empty'),kbShort=byId('kb-short');
  const k1=byId('k1'),k2=byId('k2'),k3=byId('k3'),k4=byId('k4');
  const h1=k1.querySelector('.handle'),h2=k2.querySelector('.handle'),h3=k3.querySelector('.handle'),h4=k4.querySelector('.handle');
  const kbInput=k2.querySelector('.kb-input'),kbCe=k2.querySelector('.kb-ce');
  let kbBusiness=0;h1.addEventListener('click',()=>kbBusiness++);

  function keyPress(target,key,code,init={}){
    const ev=new KeyboardEvent('keydown',{key,code,bubbles:true,cancelable:true,...init});
    target.dispatchEvent(ev);
    return ev;
  }
  const space=(t,init)=>keyPress(t,' ','Space',init);
  const arrow=(t,dir,init)=>keyPress(t,'Arrow'+dir,'Arrow'+dir,init);
  const escapeKey=t=>keyPress(t,'Escape','Escape');

  const kbEvents=[];const kbStops=[];
  const kbSortable=new Sortable([kbA,kbB,kbEmpty,kbShort],{
    draggable:'.item',handle:'.handle',delay:0,
    exclude:{plugins:[Draggable.Plugins.Mirror,Draggable.Plugins.Scrollable]},
    sensors:[Sensors.KeyboardSensor],
  });
  for(const type of ['sortable:start','sortable:sort','sortable:sorted','sortable:stop'])
    kbSortable.on(type,e=>kbEvents.push({type,e}));
  kbSortable.on('sortable:stop',e=>kbStops.push({
    cancelled:e.cancelled,oldIndex:e.oldIndex,newIndex:e.newIndex,
    oldId:e.oldContainer?e.oldContainer.id:null,newId:e.newContainer?e.newContainer.id:null,
  }));
  let kbReject=false;
  kbSortable.on('sortable:sort',e=>{if(kbReject)e.cancel();});
  await wait(30);

  const kbCount=type=>kbEvents.filter(x=>x.type===type).length;
  const lastKbSort=()=>kbEvents.filter(x=>x.type==='sortable:sort').at(-1).e;
  const lastKbSorted=()=>kbEvents.filter(x=>x.type==='sortable:sorted').at(-1).e;
  const lastKbStop=()=>kbStops[kbStops.length-1];

  /* ---------- K0: keys before pickup and editable controls ---------- */
  h1.focus();
  check(document.activeElement===h1,'keyboard handle receives real focus');
  const preArrow=arrow(h1,'Down');
  check(preArrow.defaultPrevented===false,'ArrowDown before pickup is not swallowed');
  check(kbCount('sortable:start')===0,'arrow before pickup starts no session');
  const preRepeatSpace=space(h1,{repeat:true});
  check(preRepeatSpace.defaultPrevented===false,'repeated Space without session is ignored');

  const standaloneInput=byId('kb-standalone-input');standaloneInput.focus();
  check(space(standaloneInput).defaultPrevented===false,'Space in standalone input passes through');
  check(kbCount('sortable:start')===0,'standalone input keydown does not start sorting');
  kbInput.focus();
  check(space(kbInput).defaultPrevented===false,'Space in item input passes through');
  check(kbCount('sortable:start')===0,'input inside item does not start sorting');
  kbCe.focus();
  check(space(kbCe).defaultPrevented===false,'Space in contenteditable passes through');
  check(kbCount('sortable:start')===0,'contenteditable keydown does not start sorting');
  const kbTextarea=byId('kb-textarea');kbTextarea.focus();
  check(space(kbTextarea).defaultPrevented===false,'Space in textarea passes through');
  check(kbCount('sortable:start')===0,'textarea keydown does not start sorting');
  const kbSelect=byId('kb-select');kbSelect.focus();
  check(space(kbSelect).defaultPrevented===false,'Space in select passes through');
  check(kbCount('sortable:start')===0,'select keydown does not start sorting');

  /* ---------- K1: same-list pickup, repeat guard, moves, commit ---------- */
  h1.focus();
  const pickEv=space(h1);
  check(pickEv.defaultPrevented===true,'pickup Space is consumed');
  check(kbSortable.dragging===true,'Space pickup activates Sortable drag state');
  check(kbSortable.originalSource===k1&&kbSortable.source===k1,'keyboard session drags the original node directly (source===originalSource)');
  check(kbCount('sortable:start')===1,'exactly one sortable:start for pickup');
  const start1=kbEvents.find(x=>x.type==='sortable:start').e;
  check(start1.startIndex===0&&start1.startContainer===kbA,'sortable:start reports kb-a index 0');
  check(countId('k1')===1,'no duplicate k1 subtree immediately after pickup');
  check(k1.querySelector('.handle')===h1&&document.activeElement===h1,'the same original handle keeps focus during preview');

  const repeatPick=space(h1,{repeat:true});
  check(repeatPick.defaultPrevented===true,'auto-repeat Space while picked is consumed');
  check(kbCount('sortable:stop')===0&&kbSortable.dragging===true,'repeated keydown does not commit or end the session');
  check(kbCount('sortable:start')===1,'repeated Space does not emit another start');

  arrow(h1,'Down');
  check(directItemIds(kbA)==='k2,k1,k3,k4','ArrowDown moves k1 past previous? next sibling k2');
  check(kbCount('sortable:sort')===1&&kbCount('sortable:sorted')===1,'one candidate emits one sort and one sorted');
  check(lastKbSort().currentIndex===0&&lastKbSort().over===k2,'first sort candidate targets k2 at current index 0');
  check(lastKbSorted().oldIndex===0&&lastKbSorted().newIndex===1,'sorted reports 0 -> 1');
  check(document.activeElement===h1,'focus remains on original handle after move');
  check(countId('k1')===1,'no duplicate same-id subtree after move');

  arrow(h1,'Down');
  check(directItemIds(kbA)==='k2,k3,k1,k4','second ArrowDown moves k1 past k3');
  arrow(h1,'Up');
  check(directItemIds(kbA)==='k2,k1,k3,k4','ArrowUp moves k1 back past k3');
  arrow(h1,'Up');
  check(directItemIds(kbA)==='k1,k2,k3,k4','ArrowUp moves k1 to the top');
  const sortsAtTop=kbCount('sortable:sort');
  arrow(h1,'Up');
  check(directItemIds(kbA)==='k1,k2,k3,k4','ArrowUp at top boundary keeps position');
  check(kbCount('sortable:sort')===sortsAtTop,'boundary ArrowUp emits no candidate sort');

  arrow(h1,'Down');
  arrow(h1,'Down');
  check(directItemIds(kbA)==='k2,k3,k1,k4','preview order before commit');
  const commitEv=space(h1);
  check(commitEv.defaultPrevented===true,'commit Space is consumed');
  check(kbSortable.dragging===false,'drag state cleared after commit');
  check(kbCount('sortable:start')===1&&kbCount('sortable:stop')===1,'pickup/commit produced one start and one stop');
  check(lastKbStop().cancelled===false,'commit sortable:stop has cancelled=false');
  check(lastKbStop().oldId==='kb-a'&&lastKbStop().newId==='kb-a','commit stop stays in kb-a');
  check(lastKbStop().oldIndex===0&&lastKbStop().newIndex===2,'commit stop reports start 0 and final index 2');
  check(directItemIds(kbA)==='k2,k3,k1,k4','commit preserves preview order');
  check(document.activeElement===h1,'focus remains on original handle after commit');
  check(k1.querySelector('.handle')===h1,'handle node object identity preserved after commit');
  h1.click();
  check(kbBusiness===1,'business click listener on original handle survives commit');
  check(kbInput.value==='keep-me'&&k2.querySelector('.kb-input')===kbInput,'form value and input node identity preserved');
  check(kbCe.isConnected&&k2.querySelector('.kb-ce')===kbCe,'contenteditable node identity preserved');
  check(countId('k1')===1,'no duplicate same-id subtree after commit');

  /* ---------- K2: rejected candidates keep state; Escape rolls back ---------- */
  kbReject=true;
  h3.focus();
  check(document.activeElement===h3,'focus moves to h3 for rejection scenario');
  space(h3);
  check(kbSortable.dragging===true,'rejection-scenario pickup succeeds');
  check(kbCount('sortable:start')===2,'second session emits its own start');
  const orderAtPickup=directItemIds(kbA);
  check(orderAtPickup==='k2,k3,k1,k4','k3 starts at index 1');
  const sortsBeforeReject=kbCount('sortable:sort');
  const sortedBeforeReject=kbCount('sortable:sorted');

  arrow(h3,'Up');
  check(directItemIds(kbA)===orderAtPickup,'rejected Up candidate leaves DOM order untouched');
  check(lastKbSort().canceled()===true,'rejected sort event was canceled');
  arrow(h3,'Down');
  check(directItemIds(kbA)===orderAtPickup,'rejected Down candidate leaves DOM order untouched');
  check(kbCount('sortable:sort')===sortsBeforeReject+2,'both rejected presses still went through sortable:sort');
  check(kbCount('sortable:sorted')===sortedBeforeReject,'rejected candidates produce no sortable:sorted');
  check(kbSortable.dragging===true&&kbCount('sortable:stop')===1,'candidate rejection does not terminate the session');
  check(document.activeElement===h3,'focus stays on h3 after rejected candidates');

  kbReject=false;
  arrow(h3,'Down');
  check(directItemIds(kbA)==='k2,k1,k3,k4','accepted move after rejection moves k3 past k1');
  check(kbCount('sortable:sorted')===sortedBeforeReject+1,'accepted candidate emits sorted');

  escapeKey(h3);
  check(kbSortable.dragging===false,'Escape ends the session');
  check(directItemIds(kbA)===orderAtPickup,'Escape restores the original container and sibling position');
  check(kbCount('sortable:stop')===2,'Escape produced the second stop');
  check(lastKbStop().cancelled===true,'Escape stop has cancelled=true');
  check(lastKbStop().oldId==='kb-a'&&lastKbStop().newId==='kb-a','cancel stop reports restored container kb-a');
  check(lastKbStop().oldIndex===1&&lastKbStop().newIndex===1,'cancel stop reports restored index 1');
  check(document.activeElement===h3,'focus remains on the original handle after Escape rollback');
  check(k3.querySelector('.handle')===h3,'Escape keeps the same original handle node');
  check(countId('k3')===1,'no duplicate k3 subtree after cancel');

  /* ---------- K3: cross-container arrows, logical index, empty target ---------- */
  h1.focus();
  space(h1);
  check(kbCount('sortable:start')===3,'third session starts');
  check(kbEvents.filter(x=>x.type==='sortable:start').at(-1).e.startIndex===2,'cross-container session picks k1 at index 2');

  arrow(h1,'Right');
  check(directItemIds(kbB)==='m1,m2,k1,m3','Right keeps logical index 2 in kb-b (insert before m3)');
  check(directItemIds(kbA)==='k2,k3,k4','source leaves kb-a');
  check(lastKbSort().over===byId('m3')&&lastKbSort().overContainer===kbB,'cross-container candidate targets same-index sibling m3');
  check(lastKbSorted().oldContainer===kbA&&lastKbSorted().newContainer===kbB&&lastKbSorted().newIndex===2,'sorted reports kb-a -> kb-b at index 2');
  check(document.activeElement===h1,'focus follows the same handle across containers');

  arrow(h1,'Right');
  check(directItemIds(kbEmpty)==='k1','Right enters the empty container');
  check(lastKbSort().over==null&&lastKbSort().overContainer===kbEmpty,'empty-container candidate targets the container itself');
  check(lastKbSorted().newContainer===kbEmpty&&lastKbSorted().newIndex===0,'move into empty container reports index 0');

  arrow(h1,'Right');
  check(directItemIds(kbShort)==='k1,s1','Right into shorter target inserts at kept logical index (before s1)');
  const sortsAtLast=kbCount('sortable:sort');
  arrow(h1,'Right');
  check(directItemIds(kbShort)==='k1,s1','Right at last configured container keeps position');
  check(kbCount('sortable:sort')===sortsAtLast,'boundary Right emits no candidate');

  arrow(h1,'Left');
  check(directItemIds(kbEmpty)==='k1','Left moves back into the now-empty kb-empty');
  arrow(h1,'Left');
  check(directItemIds(kbB)==='k1,m1,m2,m3','Left keeps logical index 0 in kb-b');
  arrow(h1,'Left');
  check(directItemIds(kbA)==='k1,k2,k3,k4','Left returns k1 to kb-a at index 0');
  const sortsAtFirst=kbCount('sortable:sort');
  arrow(h1,'Left');
  check(directItemIds(kbA)==='k1,k2,k3,k4','Left at first configured container keeps position');
  check(kbCount('sortable:sort')===sortsAtFirst,'boundary Left emits no candidate');

  space(h1);
  check(lastKbStop().cancelled===false,'cross-container round trip commits');
  check(lastKbStop().newId==='kb-a'&&lastKbStop().newIndex===0,'commit after round trip reports kb-a index 0');
  check(directItemIds(kbA)==='k1,k2,k3,k4','cross-container round trip leaves original order');
  check(document.activeElement===h1&&k1.querySelector('.handle')===h1,'same handle focused and identical after cross-container round trip');

  /* ---------- K4: re-entrant cancel() inside sortable:sort, then re-sort ---------- */
  const reList=byId('kb-re-list'),r1=byId('r1'),hr1=r1.querySelector('.handle');
  const reEvents=[];const reStops=[];
  const reSortable=new Sortable([reList],{
    draggable:'.item',handle:'.handle',delay:0,
    exclude:{plugins:[Draggable.Plugins.Mirror,Draggable.Plugins.Scrollable]},
    sensors:[Sensors.KeyboardSensor],
  });
  for(const type of ['sortable:start','sortable:sort','sortable:sorted','sortable:stop'])
    reSortable.on(type,e=>reEvents.push({type,e}));
  reSortable.on('sortable:stop',e=>reStops.push({cancelled:e.cancelled,newIndex:e.newIndex,newId:e.newContainer?e.newContainer.id:null}));
  let reentrantCancel=true;
  reSortable.on('sortable:sort',()=>{if(reentrantCancel){reentrantCancel=false;reSortable.cancel();}});
  await wait(20);
  hr1.focus();
  space(hr1);
  check(reSortable.dragging===true,'re-entrant cancel scenario picks up');
  arrow(hr1,'Down');
  check(directItemIds(reList)==='r1,r2,r3','synchronous cancel() during sort restores order before any move');
  check(reEvents.filter(x=>x.type==='sortable:start').length===1,'re-entrant cancel: one start');
  check(reEvents.filter(x=>x.type==='sortable:stop').length===1,'re-entrant cancel: stop fires exactly once');
  check(reEvents.filter(x=>x.type==='sortable:sorted').length===0,'re-entrant cancel: no sorted after terminal stop');
  check(reStops[0].cancelled===true&&reStops[0].newIndex===0&&reStops[0].newId==='kb-re-list','re-entrant cancel stop reports restored index 0');
  check(reSortable.dragging===false,'re-entrant cancel clears dragging');
  check(document.activeElement===hr1,'re-entrant cancel keeps focus on original handle');

  space(hr1);
  check(reEvents.filter(x=>x.type==='sortable:start').length===2,'a new pickup after re-entrant cancel emits a second start');
  arrow(hr1,'Down');
  check(directItemIds(reList)==='r2,r1,r3','sorting works again after re-entrant cancel');
  space(hr1);
  check(reEvents.filter(x=>x.type==='sortable:stop').length===2,'second session stops exactly once');
  check(reStops[1].cancelled===false&&reStops[1].newIndex===1,'subsequent session commit reports index 1');
  check(directItemIds(reList)==='r2,r1,r3','subsequent sorting order committed');
  reSortable.destroy();

  /* ---------- K5: re-entrant destroy() inside sortable:sort ---------- */
  const dList=byId('kb-destroy-list'),d1=byId('d1'),hd1=d1.querySelector('.handle');
  const dEvents=[];const dStops=[];
  const destroySortable=new Sortable([dList],{
    draggable:'.item',handle:'.handle',delay:0,
    exclude:{plugins:[Draggable.Plugins.Mirror,Draggable.Plugins.Scrollable]},
    sensors:[Sensors.KeyboardSensor],
  });
  for(const type of ['sortable:start','sortable:sort','sortable:sorted','sortable:stop'])
    destroySortable.on(type,e=>dEvents.push({type,e}));
  destroySortable.on('sortable:stop',e=>dStops.push({cancelled:e.cancelled,newIndex:e.newIndex}));
  destroySortable.on('sortable:sort',()=>{destroySortable.destroy();});
  await wait(20);
  hd1.focus();
  space(hd1);
  arrow(hd1,'Down');
  check(directItemIds(dList)==='d1,d2','destroy during sort rolls the node back');
  check(dEvents.filter(x=>x.type==='sortable:start').length===1&&dEvents.filter(x=>x.type==='sortable:stop').length===1,'re-entrant destroy: start/stop each once');
  check(dEvents.filter(x=>x.type==='sortable:sorted').length===0,'re-entrant destroy: no sorted after teardown');
  check(dStops[0].cancelled===true&&dStops[0].newIndex===0,'destroy stop is cancelled and reports restored index');
  check(destroySortable.sensors.length===0,'destroy detaches all sensors and releases the keyboard session');
  const dEventCount=dEvents.length;
  space(hd1);arrow(hd1,'Down');arrow(hd1,'Up');escapeKey(hd1);
  await wait(10);
  check(dEvents.length===dEventCount,'keys after destroy cannot start or move a session');
  check(directItemIds(dList)==='d1,d2','order stays restored after post-destroy keys');

  /* ---------- K6: full default plugin stack (Mirror included) ---------- */
  const fullList=byId('kb-full'),f1=byId('f1'),hf1=f1.querySelector('.handle');
  const fullEvents=[];
  const fullSortable=new Sortable([fullList],{
    draggable:'.item',handle:'.handle',delay:0,
    sensors:[Sensors.KeyboardSensor],
  });
  fullSortable.on('sortable:start',e=>fullEvents.push(e));
  await wait(40);
  hf1.focus();
  space(hf1);
  check(fullSortable.source===f1,'with default plugins the keyboard source is still the original node');
  check(document.querySelectorAll('#kb-full [id="f1"]').length===1,'Mirror plugin creates no duplicate id subtree for keyboard');
  check(document.querySelectorAll('.draggable-mirror').length===0,'no mirror element is created for a keyboard session');
  arrow(hf1,'Down');
  check(directItemIds(fullList)==='f2,f1','default-plugin stack performs keyboard sort');
  check(document.querySelectorAll('#kb-full [id="f1"]').length===1,'no duplicate id after keyboard move with Mirror active');
  check(document.activeElement===hf1,'focus retained with the full default plugin stack');
  space(hf1);
  check(directItemIds(fullList)==='f2,f1','default-plugin stack commits keyboard order');
  check(fullEvents.length===1,'default-plugin stack emits one start');
  fullSortable.destroy();

  /* ---------- K7: focus on the draggable element itself ---------- */
  const bareList=byId('kb-bare'),p2=byId('p2');
  const bareStops=[];
  const bareSortable=new Sortable([bareList],{
    draggable:'.item',handle:'.handle',delay:0,
    exclude:{plugins:[Draggable.Plugins.Mirror,Draggable.Plugins.Scrollable]},
    sensors:[Sensors.KeyboardSensor],
  });
  bareSortable.on('sortable:stop',e=>bareStops.push({cancelled:e.cancelled,newIndex:e.newIndex}));
  await wait(30);
  p2.focus();
  check(document.activeElement===p2,'the bare draggable element is focusable');
  space(p2);
  check(bareSortable.dragging===true&&bareSortable.originalSource===p2,'Space on the draggable itself picks up even with a handle configured');
  escapeKey(p2);
  check(directItemIds(bareList)==='p1,p2','bare-element Escape restores position');
  check(bareStops.length===1&&bareStops[0].cancelled===true&&bareStops[0].newIndex===1,'bare-element cancel reports restored index 1');
  bareSortable.destroy();

  kbSortable.destroy();
  lines.push('OBSERVED KeyboardSensor exported='+Boolean(Sensors.KeyboardSensor));
  lines.push('BASELINE PASS assertions='+count);
 }catch(e){
  lines.push('FAIL '+(e&&e.stack?e.stack:String(e)));
 }
 document.getElementById('results').textContent=lines.join('\n');
})();
