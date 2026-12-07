'use strict';
const api=async(url,options)=>{const r=await fetch(url,options);const x=await r.json();if(!r.ok)throw new Error(x.error||'request failed');return x;};
async function refresh(){
  const jobs=await api('/api/jobs'),docs=await api('/api/documents');
  const list=document.querySelector('#jobs');list.replaceChildren();
  for(const job of jobs){
    const row=document.createElement('article');row.dataset.jobId=job.id;
    const text=document.createElement('p');text.textContent=job.id+' · '+job.state+' · '+job.published+'/'+job.total;
    const bar=document.createElement('progress');bar.max=job.total;bar.value=job.published;
    row.append(text,bar);
    const busy=job.state==='undoing';
    const finished=job.state==='undone'||job.state==='undo-conflict';
    if(!finished){
      const undo=document.createElement('button');
      undo.type='button';undo.textContent=busy?'撤回中…':'撤回整批';
      undo.disabled=busy;
      undo.onclick=async()=>{
        undo.disabled=true;
        try{
          const r=await fetch('/api/jobs/'+job.id+'/undo',{method:'POST',body:'{}'});
          if(!r.ok){const x=await r.json().catch(()=>({}));throw new Error(x.error||('撤回失败 ('+r.status+')'));}
          document.querySelector('#error').textContent='';
        }catch(e){document.querySelector('#error').textContent=e.message;}
        await refresh();
      };
      row.append(undo);
    }
    if(job.state==='undone'){
      const note=document.createElement('p');note.className='undone';note.textContent='已撤回：整批页面已恢复，发布数 0，历史保留。';
      row.append(note);
    }
    if(job.state==='undo-conflict'&&Array.isArray(job.conflicts)&&job.conflicts.length){
      const note=document.createElement('p');note.className='conflict';
      note.textContent='撤回冲突，以下页面未改动：'+job.conflicts.join(', ');
      row.append(note);
    }
    list.append(row);
  }
  const pages=document.querySelector('#pages');pages.replaceChildren();
  for(const doc of docs){const a=document.createElement('a');a.href='/pages/'+doc.id;a.textContent=doc.id+' (v'+doc.revision+')';a.target='_blank';pages.append(a,document.createElement('br'));}
}
document.querySelector('#publish').onclick=async()=>{try{await api('/api/jobs',{method:'POST',headers:{'content-type':'application/json'},body:JSON.stringify({chapters:JSON.parse(document.querySelector('#chapters').value)})});document.querySelector('#error').textContent='';await refresh();}catch(e){document.querySelector('#error').textContent=e.message;}};
refresh();setInterval(()=>refresh().catch(e=>document.querySelector('#error').textContent=e.message),300);
