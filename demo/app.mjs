import barba from '/src/core';
const log=text=>document.querySelector('#events').textContent+=text+'\n';
function animate(node,frames,data){return new Promise(resolve=>{const a=node.animate(frames,{duration:900,fill:'none'});const stop=()=>{a.cancel();resolve()};data.signal?.addEventListener('abort',stop,{once:true});a.finished.catch(()=>{}).finally(()=>{data.signal?.removeEventListener('abort',stop);resolve()})})}
barba.init({navigationMode:'replace',prefetchIgnore:true,debug:true,transitions:[{
 leave(data){log('leave '+data.current.namespace+' → '+data.next.url.path);return animate(data.current.container,[{opacity:1},{opacity:.35}],data)},
 enter(data){log('enter '+data.next.namespace);return animate(data.next.container,[{opacity:0},{opacity:1}],data)},
 after(data){log('committed '+data.next.namespace)}
}]});
document.querySelectorAll('[data-page]').forEach(b=>b.onclick=()=>{const p=barba.go(location.origin+'/'+b.dataset.page);Promise.resolve(p).then(()=>log('go settled '+b.dataset.page),e=>log('failed '+e.message))});
