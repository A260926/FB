export async function run({Sortable,check,drag}) {
 const area=document.getElementById('area');
 area.innerHTML='<div class="list" id="a"><div class="card" data-id="a">A<input value="draft"></div><div class="card" data-id="b">B</div><div class="card" data-id="c">C</div></div><div class="list" id="b"><div class="card" data-id="d">D</div></div>';
 const a=area.querySelector('#a'),b=area.querySelector('#b');
 const events=[];
 const options={group:'panels',draggable:'.card',forceFallback:true,supportPointer:false,animation:0,scroll:false,
 onEnd:e=>events.push({name:'end',old:e.oldIndex,new:e.newIndex,from:e.from.id,to:e.to.id}),
 onAdd:e=>events.push({name:'add',old:e.oldIndex,new:e.newIndex,from:e.from.id,to:e.to.id})};
 const sa=new Sortable(a,options), sb=new Sortable(b,options);
 check(sa.toArray().join()==='a,b,c','BASELINE_INITIAL a,b,c');
 const original=a.children[0],input=original.querySelector('input');let changed=0;input.addEventListener('change',()=>changed++);
 sa.sort(['c','a','b']);check(sa.toArray().join()==='c,a,b','BASELINE_SORT c,a,b');
 const r=b.children[0].getBoundingClientRect();
 await drag(original,{x:r.x+r.width/2,y:r.y+3});
 check(original.parentElement===b,'BASELINE_DRAG source-to-target');
 check(sa.toArray().join()==='c,b'&&sb.toArray().join()==='a,d','BASELINE_ORDERS c,b | a,d');
 check(input.value==='draft'&&original.querySelector('input')===input,'BASELINE_CONTROL identity-and-value');
 input.dispatchEvent(new Event('change'));check(changed===1,'BASELINE_LISTENER 1');
 check(events.filter(e=>e.name==='end').length===1&&events.filter(e=>e.name==='add').length===1,'BASELINE_EVENTS end=1 add=1');
 check(events.find(e=>e.name==='add').old===1&&events.find(e=>e.name==='add').new===0,'BASELINE_INDICES old=1 new=0');
 sa.destroy();sb.destroy();
 check(!document.querySelector('.sortable-fallback'),'BASELINE_CLEANUP no-ghost');
 area.innerHTML='<section id="host"><div slot="panels" data-id="one"></div><aside id="note"></aside><div slot="panels" data-id="two"></div></section>';
 const host=area.firstElementChild,root=host.attachShadow({mode:'open'});root.innerHTML='<slot name="panels"></slot>';
 check(root.querySelector('slot').assignedElements().map(n=>n.dataset.id).join()==='one,two','BASELINE_NATIVE_SLOT assigned=one,two');
 area.innerHTML='';
}
