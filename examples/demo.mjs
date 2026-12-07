import Sortable from '../src/Sortable.js';import AutoScroll from '../plugins/AutoScroll/AutoScroll.js';
Sortable.mount(new AutoScroll());window.Sortable=Sortable;
const data=await(await fetch('/examples/cards.json')).json();let instances=[];
window.sleep=ms=>new Promise(r=>setTimeout(r,ms));
window.reset=async(mode='nested',scroll=true)=>{
 for(const s of instances)s.destroy();instances=[];window.events=[];
 document.querySelector('#mount').innerHTML='<div class="outer '+(mode==='plain'?'plain':'')+'" id="outer"><div class="stage"><div class="columns"><div class="list" id="a"></div><div class="list" id="b"></div></div></div></div>';
 for(const id of ['a','b']){
  const list=document.querySelector('#'+id);const banner=document.createElement('div');banner.className='banner';banner.textContent=id==='a'?'Cut':'Assemble';list.append(banner);
  for(const card of data[id]){const div=document.createElement('div');div.className='item';div.dataset.id=card.id;div.textContent=card.label;list.append(div);}
  const options={group:'sequence',draggable:'.item',forceFallback:true,supportPointer:false,fallbackOnBody:false,animation:0,scroll,bubbleScroll:true,scrollSensitivity:26,scrollSpeed:7,chosenClass:'chosen',fallbackClass:'fallback'};
  for(const name of ['start','add','remove','update','sort','end'])options['on'+name[0].toUpperCase()+name.slice(1)]=e=>events.push({name,from:e.from?.id,to:e.to?.id,id:e.item.dataset.id,oldIndex:e.oldIndex,newIndex:e.newIndex,oldDraggableIndex:e.oldDraggableIndex,newDraggableIndex:e.newDraggableIndex});
  instances.push(new Sortable(list,options));
 }
 await sleep(60);
};
window.snapshot=()=>({a:document.querySelector('#a')?[...document.querySelector('#a').children].filter(n=>n.matches('.item')&&n!==Sortable.ghost&&n!==Sortable.clone).map(n=>n.dataset.id):[],b:document.querySelector('#b')?[...document.querySelector('#b').children].filter(n=>n.matches('.item')&&n!==Sortable.ghost&&n!==Sortable.clone).map(n=>n.dataset.id):[],events:[...events],ghost:!!Sortable.ghost,active:!!Sortable.active,scrolls:['outer','a','b'].map(id=>({id,x:document.getElementById(id)?.scrollLeft,y:document.getElementById(id)?.scrollTop}))});
document.querySelector('#nested').onclick=()=>reset('nested');document.querySelector('#plain').onclick=()=>reset('plain');
await reset('nested');setInterval(()=>document.querySelector('#status').textContent=JSON.stringify(snapshot(),null,2),180);window.demoReady=true;
