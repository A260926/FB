import { h } from 'preact';
import { Suspense } from 'preact/compat';
import { renderToChunks } from '../src/lib/chunked.js';
import { JSDOM } from 'jsdom';
export async function renderFixture(kind) {
  let ready=false, release;
  const pending=new Promise(r=>release=r), chunks=[];
  const leaf=kind==='row'?h('tr',{id:'loaded'},h('td',null,'ready')):kind==='option'?h('option',{id:'loaded',value:'ready'},'ready'):h('span',{id:'loaded'},'ready');
  function Later(){if(!ready)throw pending;return leaf;}
  const fallback=kind==='row'?h('tr',{id:'fallback'},h('td',null,'waiting')):kind==='option'?h('option',{id:'fallback'},'waiting'):h('i',{id:'fallback'},'waiting');
  const boundary=h(Suspense,{fallback},h(Later));
  const parent=kind==='row'?h('table',null,h('tbody',{id:'host'},boundary)):kind==='option'?h('select',{id:'host'},boundary):h('section',{id:'host'},boundary);
  const work=renderToChunks(h('html',null,h('head'),h('body',null,parent)),{onWrite:s=>chunks.push(s)});
  const shell=chunks.join(''); ready=true;release();await work;
  return {shell,html:chunks.join(''),chunks};
}
export async function parseAndApply(html) {
  const frames=[],errors=[];
  const dom=new JSDOM(html,{runScripts:'dangerously',beforeParse(w){w.requestAnimationFrame=f=>frames.push(f);w.addEventListener('error',e=>errors.push(e.message));}});
  await new Promise(resolve=>dom.window.addEventListener('load',resolve,{once:true}));
  let turns=0;while(frames.length){if(++turns>100)throw Error('unbounded frame queue');frames.shift()(0);}
  return {dom,document:dom.window.document,errors};
}
