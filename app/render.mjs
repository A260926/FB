const esc=text=>String(text).replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
function nodeHTML(node){if(node.type==='text')return esc(node.text);const tag=node.type==='blockquote'?'blockquote':node.type==='doc'?'article':'p';return `<${tag}>${(node.content||[]).map(nodeHTML).join('')}</${tag}>`;}
export function renderReview(snapshot){
 const rows=(snapshot.annotations||[]).map(a=>`<li data-comment="${esc(a.id)}"><b>${esc(a.id)}</b> ${esc(a.body)} ${a.status?`(${esc(a.status)})`:''}<pre>${esc(JSON.stringify(a.fragments||{from:a.from,to:a.to},null,2))}</pre></li>`).join('');
 return '<!doctype html><meta charset="utf-8"><title>文稿审阅</title><style>body{max-width:900px;margin:2em auto;font:16px/1.6 sans-serif}blockquote{border-left:3px solid #bbb;padding-left:1em}pre{white-space:pre-wrap}</style>'+nodeHTML(snapshot.doc)+'<aside><h2>批注</h2><ul>'+rows+'</ul></aside>';
}
