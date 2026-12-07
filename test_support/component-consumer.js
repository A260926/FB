// Fixed public consumer of the requested API. No component implementation lives here.
export async function run(check){
 const {component,mount}=await import('../components.js');
 const {h,text}=await import('../vendor/superfine/index.js');
 const host=document.createElement('main');document.body.append(host);
 const controls=new Map(),renders=new Map(),disposed=[];let setups=0;
 function Row(ctx){setups++;let count=0;return props=>{
  controls.set(props.id,{bump(){count++;ctx.invalidate()},invalidate:ctx.invalidate});
  renders.set(props.id,(renders.get(props.id)||0)+1);
  return h(count>1?'article':'section',{'data-probe':props.id},[
   h('button',{onclick:()=>{count++;ctx.invalidate()}},text(props.id+':'+count))]);
 }}
 function Child(ctx){ctx.onDispose(()=>disposed.push('child'));let count=0;controls.set('child',{bump(){count++;ctx.invalidate()},invalidate:ctx.invalidate});return ()=>h('em',{'data-probe':'child'},text('child:'+count))}
 function Parent(ctx){ctx.onDispose(()=>disposed.push('parent'));return props=>h('div',{'data-probe':'parent'},props.show?[component(Child,'child',{})]:[])}
 function Root(ctx){controls.set('root',{invalidate:ctx.invalidate});return props=>h('div',{},[...props.ids.map(id=>component(Row,id,{id})),component(Parent,'parent',{show:props.show})])}
 const app=mount(host,component(Root,'root',{ids:['a','b'],show:true}));await app.flush();
 check(setups===2,'each keyed row setup once');
 const b=host.querySelector('[data-probe="b"]'),rb=renders.get('b');
 controls.get('a').bump();controls.get('a').bump();await app.flush();
 check(renders.get('a')===2&&renders.get('b')===rb,'coalesced local refresh leaves sibling unrendered');
 check(host.querySelector('[data-probe="a"]').tagName==='ARTICLE','local component changes root tag');
 app.update(component(Root,'root',{ids:['b','a'],show:true}));await app.flush();
 check(host.querySelector('[data-probe="b"]')===b&&setups===2,'parent reorder keeps instances and sibling DOM');
 check(host.querySelector('[data-probe="a"]').textContent==='a:2','parent uses latest child VNode after root replacement');
 const late=controls.get('child').invalidate;late();app.update(component(Root,'root',{ids:['a'],show:false}));await app.flush();
 check(disposed.filter(x=>x==='child').length===1&&!host.querySelector('[data-probe="child"]'),'ancestor removal cancels child work');
 late();await app.flush();check(!host.querySelector('[data-probe="child"]'),'stale invalidation cannot resurrect removed child');
 app.unmount();check(host.childNodes.length===0&&disposed.filter(x=>x==='parent').length===1,'recursive unmount runs parent disposer once');host.remove();
 const {mountDirectory,fixture}=await import('../app/tree.js');
 const directoryHost=document.createElement('main');document.body.append(directoryHost);
 const directory=mountDirectory(directoryHost,fixture());await directory.flush();
 const directoryDocs=directoryHost.querySelector('[data-node="docs"]');
 check(directoryHost.querySelectorAll('[data-node]').length===4,'production directory initial tree');
 const read=id=>Number(directoryHost.querySelector('[data-count="'+id+'"]').textContent);
 const rootCount=read('root'),assetsCount=read('assets');
 directoryHost.querySelector('[data-toggle="docs"]').click();await directory.flush();
 check(!directoryHost.querySelector('[data-node="draft"]'),'production event collapses docs');
 check(read('root')===rootCount&&read('assets')===assetsCount,'production directory isolates recursive refresh');
 const reordered=fixture();reordered.children.reverse();directory.update(reordered);await directory.flush();
 check(directoryHost.querySelector('[data-node="docs"]')===directoryDocs&&!directoryHost.querySelector('[data-node="draft"]'),'production props update keeps reordered component state');
 directory.unmount();check(directoryHost.childNodes.length===0,'production directory unmount');directoryHost.remove();
}
