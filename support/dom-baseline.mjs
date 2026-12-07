import assert from 'node:assert/strict';
import {window,load} from './load-dom.mjs';
const {Sortable,Sensors,Draggable}=load('/src/index.js');
let count=0;
function check(ok,message){assert.ok(ok,message);count++;console.log('PASS '+message);}
const wait=ms=>new Promise(r=>setTimeout(r,ms));
try{
 document.body.innerHTML='<ul id="left"><li class="item" id="a"><button class="handle">A</button></li><li class="item" id="b"><button class="handle">B</button></li></ul><ul id="right"></ul>';
 const left=document.getElementById('left'),right=document.getElementById('right'),a=document.getElementById('a'),b=document.getElementById('b'),handle=a.firstElementChild;
 let business=0;handle.addEventListener('click',()=>business++);
 const sortable=new Sortable([left,right],{draggable:'.item',handle:'.handle',placedTimeout:0,exclude:{plugins:[Draggable.Plugins.Mirror,Draggable.Plugins.Scrollable]}});
 const sensor=new Sensors.Sensor([left,right],{draggable:'.item',delay:0});
 const events=[];for(const type of ['sortable:start','sortable:sort','sortable:sorted','sortable:stop'])sortable.on(type,e=>events.push({type,e}));
 let reject=false;sortable.on('sortable:sort',e=>{if(reject)e.cancel();});
 function trigger(Type,target){sensor.trigger(left,new Type({target,container:left,originalSource:a,clientX:0,clientY:0,originalEvent:new MouseEvent('mousemove')}));}
 trigger(Sensors.DragStartSensorEvent,handle);await wait(30);
 check(sortable.dragging&&sortable.originalSource===a&&sortable.source!==a&&a.style.display==='none','existing sensor start creates clone preview');
 trigger(Sensors.DragMoveSensorEvent,b);trigger(Sensors.DragStopSensorEvent,b);
 check([...left.children].map(e=>e.id).join(',')==='b,a','existing sortable move commits DOM order');
 check(left.lastElementChild===a&&a.firstElementChild===handle,'commit preserves original subtree objects');
 handle.click();check(business===1,'business listener remains on original button');
 check(events.filter(e=>e.type==='sortable:start').length===1&&events.filter(e=>e.type==='sortable:stop').length===1,'start and stop each fire once');
 reject=true;trigger(Sensors.DragStartSensorEvent,handle);await wait(30);trigger(Sensors.DragMoveSensorEvent,b);trigger(Sensors.DragStopSensorEvent,b);
 check([...left.children].map(e=>e.id).join(',')==='b,a','sort event cancellation leaves order unchanged');
 reject=false;trigger(Sensors.DragStartSensorEvent,handle);await wait(30);trigger(Sensors.DragMoveSensorEvent,right);trigger(Sensors.DragStopSensorEvent,right);
 check(a.parentNode===right&&right.firstElementChild===a,'move into empty container commits original node');
 sortable.destroy();
 console.log('OBSERVED KeyboardSensor exported='+Boolean(Sensors.KeyboardSensor));
 console.log('DOM BASELINE PASS assertions='+count);
}finally{await window.happyDOM.close();}
