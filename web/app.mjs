const $=id=>document.getElementById(id);async function request(url,options){const r=await fetch(url,options),v=await r.json();if(!r.ok)throw new Error(v.error);return v;}
async function refresh(){const items=await request('/api/profiles');$('profile').replaceChildren(...items.map(x=>{const o=document.createElement('option');o.value=x.id;o.textContent=x.id+': '+x.samples+' samples / '+x.duration+' μs';return o;}));$('raw').textContent=JSON.stringify(await request('/api/raw?id='+$('profile').value),null,2);}
function query(){return new URLSearchParams({id:$('profile').value,from:$('from').value,to:$('to').value,focus:$('focus').value});}
$('capture').onclick=async()=>{try{await request('/api/capture',{method:'POST'});await refresh();}catch(e){$('status').textContent=e.message;}};
$('analyze').onclick=async()=>{try{const report=await request('/api/analyze?'+query());const {renderAttribution}=await import('/app-view.mjs');renderAttribution($('trees'),report);$('status').textContent=report.total+' μs selected';}catch(e){$('status').textContent=e.message;}};
$('export').onclick=()=>location.href='/api/export?'+query();await refresh();
