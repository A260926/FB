// application context; the drag engine and default scroll hook are upstream.
export async function mountBoard(root) {
  const {cards}=await (await fetch('/fixtures/cards.json')).json();
  root.innerHTML=`<header><button id="single">单容器</button> <button id="chain">滚动接力</button><span id="mode">单容器</span><div id="palette" class="card" draggable="true" data-card="build">拖这张卡片到列表</div></header>
  <div id="outer" data-zone="outer"><div id="canvas"><div id="inner" data-zone="inner"><div id="items"></div></div>
  <div id="other" data-zone="other">外层放置区</div></div></div><pre id="events"></pre><div id="page-zone" data-zone="page">页面放置区</div>`;
  const style=document.createElement('style');
  style.textContent=`*{box-sizing:border-box}html{scroll-behavior:auto}body{margin:0;font:16px sans-serif}header{height:60px;padding:12px}#outer{position:relative;margin:20px;width:440px;height:340px;overflow:auto;border:4px solid #467}#canvas{position:relative;width:1100px;height:1100px;background:#eef}#inner{position:absolute;left:40px;top:40px;width:310px;height:230px;overflow:auto;border:3px solid #888;background:white}#items{width:700px;height:900px;padding:4px}.card{width:260px;height:70px;margin-bottom:8px;background:#cce;border:1px solid #457;padding:12px;touch-action:none}#palette{position:fixed;left:550px;top:10px;height:44px;z-index:10}#other{position:absolute;left:400px;top:400px;width:250px;height:250px;background:#ced}#events{height:100px;overflow:auto}#page-zone{height:1400px;width:1800px;background:linear-gradient(#fef,#ded)}.dnd-poly-drag-image{pointer-events:none!important}`;
  root.prepend(style);
  const items=root.querySelector('#items');
  for(const card of cards){const el=document.createElement('div');el.className='card';el.draggable=true;el.dataset.card=card.id;el.textContent=card.label;items.appendChild(el);}
  const events=[];
  function record(e){events.push({type:e.type,target:e.target.dataset.card||e.target.dataset.zone||e.target.id,clientX:e.clientX,clientY:e.clientY});root.querySelector('#events').textContent=JSON.stringify(events.slice(-5),null,2);}
  root.addEventListener('dragstart',e=>{e.dataTransfer.setData('text/plain',e.target.dataset.card);e.dataTransfer.effectAllowed='move';record(e);});
  for(const name of ['dragenter','dragover'])root.addEventListener(name,e=>{if(e.target.closest('[data-zone]')){e.preventDefault();e.dataTransfer.dropEffect='move';record(e);}});
  root.addEventListener('drop',e=>{e.preventDefault();record(e);const id=e.dataTransfer.getData('text/plain');const source=items.querySelector(`[data-card="${id}"]`);if(source)source.dataset.lastDrop=e.target.dataset.card||e.target.dataset.zone||e.target.id;});
  root.addEventListener('dragend',record);
  function setMode(mode){
    const hook=mode==='chain'?MobileDragDrop.createScrollChainOverride({threshold:60,velocity:16}):MobileDragDrop.scrollBehaviourDragImageTranslateOverride;
    MobileDragDrop.polyfill({forceApply:true,iterationInterval:30,dragImageTranslateOverride:hook});
    root.querySelector('#mode').textContent=mode;
    return hook;
  }
  root.querySelector('#single').onclick=()=>setMode('single');
  root.querySelector('#chain').onclick=()=>setMode('chain');
  setMode('single');
  return {root,events,setMode,inner:root.querySelector('#inner'),outer:root.querySelector('#outer'),items};
}
