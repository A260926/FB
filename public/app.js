'use strict';
const api=async(url,options)=>{const r=await fetch(url,options);const x=await r.json();if(!r.ok)throw new Error(x.error||'request failed');return x;};
async function refresh(){
  const jobs=await api('/api/jobs'),docs=await api('/api/documents');
  const list=document.querySelector('#jobs');list.replaceChildren();
  for(const job of jobs){const row=document.createElement('article');row.dataset.jobId=job.id;const text=document.createElement('p');text.textContent=job.id+' · '+job.state+' · '+job.published+'/'+job.total;const bar=document.createElement('progress');bar.max=job.total;bar.value=job.published;row.append(text,bar);list.append(row);}
  const pages=document.querySelector('#pages');pages.replaceChildren();
  for(const doc of docs){const a=document.createElement('a');a.href='/pages/'+doc.id;a.textContent=doc.id+' (v'+doc.revision+')';a.target='_blank';pages.append(a,document.createElement('br'));}
}
document.querySelector('#publish').onclick=async()=>{try{await api('/api/jobs',{method:'POST',headers:{'content-type':'application/json'},body:JSON.stringify({chapters:JSON.parse(document.querySelector('#chapters').value)})});document.querySelector('#error').textContent='';await refresh();}catch(e){document.querySelector('#error').textContent=e.message;}};
refresh();setInterval(()=>refresh().catch(e=>document.querySelector('#error').textContent=e.message),300);
