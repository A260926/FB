(async()=>{
 const lines=[];let count=0;
 function check(ok,message){if(!ok)throw Error(message);count++;lines.push('PASS '+message);}
 const wait=ms=>new Promise(r=>setTimeout(r,ms));
 try{
  const {Sortable,Sensors,Draggable}=appRequire('/src/index.js');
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
  lines.push('OBSERVED KeyboardSensor exported='+Boolean(Sensors.KeyboardSensor));
  lines.push('BASELINE PASS assertions='+count);
 }catch(e){lines.push('FAIL '+e.stack);}
 document.getElementById('results').textContent=lines.join('\n');
})();
