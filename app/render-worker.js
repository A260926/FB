'use strict';
const workerpool = require('../vendor/workerpool/src');
const escape = s => String(s).replace(/[&<>"']/g,c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
async function render(chapters) {
  for (let i=0;i<chapters.length;i++) {
    const chapter=chapters[i];
    const html='<!doctype html><html lang="zh-CN"><meta charset="utf-8"><title>'+escape(chapter.title)+'</title><article><h1>'+escape(chapter.title)+'</h1>'+chapter.paragraphs.map(p=>'<p>'+escape(p)+'</p>').join('')+'</article></html>';
    workerpool.workerEmit({kind:'page', page:{id:chapter.id,html}, ordinal:i+1, total:chapters.length});
    await new Promise(resolve=>setImmediate(resolve));
  }
  return {rendered:chapters.length};
}
workerpool.worker({render});
