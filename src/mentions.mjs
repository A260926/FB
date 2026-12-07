// Inline people mention controller for the pell editor.
// All state is per mount, so multiple composers never share a context.
const SHOW_TEXT=4;
const FILTER_ACCEPT=1,FILTER_REJECT=2;
const QUERY_CHAR=/[\p{L}\p{N}_-]/u;
const QUERY_RE=/^[\p{L}\p{N}_-]*$/u;
const WHITESPACE=/\s/;
const FORMAT_TAGS=new Set(['B','I','STRONG','EM','U','SPAN']);
const BLOCK_TAGS=new Set(['DIV','P','LI','H1','H2','H3','H4','H5','H6','BLOCKQUOTE','PRE','SECTION','ARTICLE','TD','TH','UL','OL','TABLE','TR','HEADER','FOOTER']);
const BARRIER_SELECTOR='br,hr,a,code,pre,[contenteditable="false"]';
const NESTED_BLOCK_SELECTOR='div,p,li,h1,h2,h3,h4,h5,h6,blockquote,pre,section,article,td,th,ul,ol,table,tr,header,footer';
const FORMAT_SELECTOR='b,i,strong,em,u,span';
let popupSeq=0;

const isFormat=el=>el&&el.nodeType===1&&FORMAT_TAGS.has(el.tagName);
const isBlock=el=>el&&el.nodeType===1&&BLOCK_TAGS.has(el.tagName);
const sameBoundary=(a,b)=>!!a&&!!b&&a.node===b.node&&a.offset===b.offset;
const sameContext=(a,b)=>!!a&&!!b&&a.block===b.block&&a.query===b.query&&sameBoundary(a.start,b.start)&&sameBoundary(a.end,b.end);

// Every element between a text node and its block must be a plain formatting wrapper.
function chainOk(node,block){
 let el=node.parentElement;
 while(el&&el!==block){
  if(!isFormat(el)||el.getAttribute('contenteditable')==='false'||el.classList.contains('mention'))return false;
  el=el.parentElement;
 }
 return el===block;
}

function collectBarriers(block){
 const out=[...block.querySelectorAll(BARRIER_SELECTOR)];
 for(const el of block.querySelectorAll(NESTED_BLOCK_SELECTOR))if(el!==block)out.push(el);
 return out;
}

function makeWalker(document,block){
 return document.createTreeWalker(block,SHOW_TEXT,{
  acceptNode(textNode){
   let el=textNode.parentElement;
   while(el&&el!==block){
    if(el.matches(BARRIER_SELECTOR))return FILTER_REJECT;
    el=el.parentElement;
   }
   return FILTER_ACCEPT;
  }
 });
}

// Character immediately after the caret; a blocked boundary counts as a non-word character.
function peekNext(document,node,offset,block,walker,barriers){
 if(offset<node.data.length)return node.data[offset];
 walker.currentNode=node;
 const next=walker.nextNode();
 if(!next)return null;
 if(!chainOk(next,block))return ' ';
 const gap=document.createRange();
 gap.setStart(node,node.data.length);gap.setEnd(next,0);
 if(barriers.some(b=>gap.intersectsNode(b)))return ' ';
 return next.data[0]??null;
}

// null: block start (trigger allowed), false: blocked boundary (no trigger), string: previous char.
function peekPrevChar(document,node,block,walker,barriers){
 walker.currentNode=node;
 const prev=walker.previousNode();
 if(!prev)return null;
 if(!chainOk(prev,block))return false;
 const gap=document.createRange();
 gap.setStart(prev,prev.data.length);gap.setEnd(node,0);
 if(barriers.some(b=>gap.intersectsNode(b)))return false;
 return prev.data[prev.data.length-1]??null;
}

// Find the active @query context from the real DOM and Selection. UTF-16 offsets throughout.
function scan(content,window){
 const document=content.ownerDocument;
 const selection=window.getSelection();
 if(!selection||selection.rangeCount!==1||!selection.isCollapsed)return null;
 if(document.activeElement!==content)return null;
 let node=selection.anchorNode,offset=selection.anchorOffset;
 if(!node||!content.contains(node))return null;
 if(node.nodeType===1){
  const kids=node.childNodes;
  const after=offset<kids.length?kids[offset]:null;
  const before=offset>0?kids[offset-1]:null;
  if(after&&after.nodeType===3){node=after;offset=0;}
  else if(before&&before.nodeType===3){node=before;offset=before.data.length;}
  else return null;
 }
 if(node.nodeType!==3)return null;
 let block=node.parentElement;
 while(block&&block!==content&&!isBlock(block))block=block.parentElement;
 if(!block)return null;
 if(!chainOk(node,block))return null;
 const barriers=collectBarriers(block);
 const walker=makeWalker(document,block);
 // Caret in the middle of a word never opens the popup.
 const afterChar=peekNext(document,node,offset,block,walker,barriers);
 if(afterChar&&QUERY_CHAR.test(afterChar))return null;
 let current=node,currentOffset=offset,start=null;
 while(true){
  let k=currentOffset-1;
  for(;k>=0;k--){
   const ch=current.data[k];
   if(ch==='@'){
    if(k===0){
     const prev=peekPrevChar(document,current,block,walker,barriers);
     if(prev===false)return null;
     if(prev!==null&&!WHITESPACE.test(prev))return null;
    }else if(!WHITESPACE.test(current.data[k-1]))return null;
    start={node:current,offset:k};
    break;
   }
   if(!QUERY_CHAR.test(ch))return null;
  }
  if(start)break;
  walker.currentNode=current;
  const prev=walker.previousNode();
  if(!prev)return null;
  if(!chainOk(prev,block))return null;
  const gap=document.createRange();
  gap.setStart(prev,0);gap.setEnd(current,0);
  if(barriers.some(b=>gap.intersectsNode(b)))return null;
  current=prev;currentOffset=current.data.length;
 }
 const end={node,offset};
 const range=document.createRange();
 range.setStart(start.node,start.offset);range.setEnd(end.node,end.offset);
 const full=range.toString();
 if(full[0]!=='@')return null;
 const query=full.slice(1);
 if(!QUERY_RE.test(query))return null;
 return {block,query,start,end};
}

export function createMentions({host,content,suggest,onCommit}){
 const document=content.ownerDocument,window=document.defaultView;
 const popup=document.createElement('div');
 popup.className='mention-popup';
 popup.hidden=true;
 popup.id='mention-popup-'+(++popupSeq);
 popup.setAttribute('role','listbox');
 popup.setAttribute('aria-label','人员候选');
 const status=document.createElement('div');
 status.className='mention-status';
 status.setAttribute('role','status');
 status.setAttribute('aria-live','polite');
 popup.append(status);
 host.append(popup);
 content.setAttribute('role','combobox');
 content.setAttribute('aria-autocomplete','list');
 content.setAttribute('aria-expanded','false');
 content.setAttribute('aria-controls',popup.id);
 content.setAttribute('aria-activedescendant','');

 let disposed=false,composing=false,scanQueued=false;
 let context=null,controller=null,state='idle',items=[],active=-1,dismissed=null;

 const isOpen=()=>!popup.hidden;

 function render(){
  const open=context!==null;
  popup.hidden=!open;
  content.setAttribute('aria-expanded',open?'true':'false');
  content.setAttribute('aria-controls',popup.id);
  content.setAttribute('aria-activedescendant','');
  popup.querySelectorAll('[role="option"]').forEach(option=>option.remove());
  if(state==='loading')status.textContent='正在查询人员…';
  else if(state==='error')status.textContent='人员查询失败';
  else if(state==='ready'&&items.length===0)status.textContent='无匹配人员';
  else status.textContent='';
  if(state==='ready'){
   items.forEach((person,index)=>{
    const option=document.createElement('div');
    option.setAttribute('role','option');
    option.id=popup.id+'-opt-'+index;
    option.dataset.id=person.id;
    option.setAttribute('aria-selected',index===active?'true':'false');
    option.textContent=person.label;
    popup.append(option);
   });
   if(active>=0)content.setAttribute('aria-activedescendant',popup.id+'-opt-'+active);
  }
  positionPopup();
 }

 function positionPopup(){
  try{
   const selection=window.getSelection();
   if(!selection||!selection.rangeCount)return;
   const rect=selection.getRangeAt(0).getBoundingClientRect();
   if(rect&&(rect.width||rect.height||rect.top||rect.left)){
    popup.style.position='fixed';
    popup.style.left=rect.left+'px';
    popup.style.top=(rect.bottom+2)+'px';
   }
  }catch{/* layout unavailable (e.g. offline DOM) */}
 }

 function resetContext(abort){
  if(abort&&controller)controller.abort();
  context=null;controller=null;state='idle';items=[];active=-1;
 }

 function closeCurrent(byUser){
  if(context&&byUser)dismissed=context;
  resetContext(true);
  render();
 }

 function startContext(next){
  resetContext(true);
  context=next;dismissed=null;state='loading';
  controller=new AbortController();
  render();
  const signal=controller.signal;
  Promise.resolve()
   .then(()=>suggest(next.query,{signal}))
   .then(list=>{
    if(disposed||context!==next||!validate(next))return;
    const seen=new Set();
    items=(Array.isArray(list)?list:[]).filter(person=>person&&typeof person.id==='string'&&!seen.has(person.id)&&seen.add(person.id));
    state='ready';active=items.length?0:-1;
    render();
   })
   .catch(()=>{
    if(disposed||context!==next||!validate(next))return;
    state='error';items=[];active=-1;
    render();
   });
 }

 function refresh(){
  scanQueued=false;
  if(disposed||composing)return;
  const next=scan(content,window);
  if(!next){
   if(context)closeCurrent(false);
   return;
  }
  if(context&&sameContext(context,next))return;
  if(dismissed&&sameContext(dismissed,next))return;
  startContext(next);
 }

 function schedule(){
  if(disposed||composing||scanQueued)return;
  scanQueued=true;
  queueMicrotask(refresh);
 }

 function validate(ctx){
  if(disposed||composing||document.activeElement!==content)return false;
  // Re-read the live DOM and Selection; a same-HTML re-render produces fresh
  // node identities, so the old context can never compare equal.
  const live=scan(content,window);
  return !!live&&sameContext(live,ctx);
 }

 function commit(ctx,person){
  let range;
  try{
   range=document.createRange();
   range.setStart(ctx.start.node,ctx.start.offset);
   range.setEnd(ctx.end.node,ctx.end.offset);
   if(range.toString()!=='@'+ctx.query)return false;
   // Only remember formatting wrappers touched by the token so unrelated empty nodes stay alone.
   const wrappers=[...ctx.block.querySelectorAll(FORMAT_SELECTOR)].filter(el=>range.intersectsNode(el));
   range.deleteContents();
   const chip=document.createElement('span');
   chip.className='mention';
   chip.contentEditable='false';
   chip.dataset.mentionId=person.id;
   chip.textContent='@'+person.label;
   range.insertNode(chip);
   const space=document.createTextNode(' ');
   chip.after(space);
   for(const wrapper of wrappers.reverse()){
    if(wrapper.isConnected&&wrapper.textContent===''&&wrapper.children.length===0)wrapper.remove();
   }
   const selection=window.getSelection();
   if(selection){
    const caretRange=document.createRange();
    caretRange.setStart(space,1);
    caretRange.collapse(true);
    selection.removeAllRanges();
    selection.addRange(caretRange);
   }
  }catch{return false;}
  resetContext(true);
  render();
  if(typeof onCommit==='function')onCommit();
  return true;
 }

 function choose(id){
  if(disposed||composing||state!=='ready'||!context)return false;
  const person=items.find(candidate=>candidate.id===id);
  if(!person)return false;
  const ctx=context;
  if(!validate(ctx))return false;
  return commit(ctx,person);
 }

 function moveActive(delta){
  if(!items.length)return;
  active=(active+delta+items.length)%items.length;
  render();
  const option=popup.querySelector('#'+popup.id+'-opt-'+active);
  if(option&&typeof option.scrollIntoView==='function')option.scrollIntoView({block:'nearest'});
 }

 function onKeydown(event){
  if(disposed)return;
  // While an IME composition owns the keyboard, everything belongs to the IME.
  if(composing||event.isComposing||event.keyCode===229)return;
  if(!isOpen())return;
  if(event.key==='ArrowDown'||event.key==='ArrowUp'){
   if(state==='ready'&&items.length){event.preventDefault();moveActive(event.key==='ArrowDown'?1:-1);}
   return;
  }
  if(event.key==='Enter'){
   if(state==='ready'&&items.length&&validate(context)){
    event.preventDefault();
    choose(items[active>=0?active:0].id);
   }
   return;
  }
  if(event.key==='Escape'&&context){
   event.preventDefault();
   closeCurrent(true);
  }
 }

 function onInput(event){
  if(composing||event.isComposing)return;
  schedule();
 }

 function onCompositionStart(){
  composing=true;
  dismissed=null;
  if(context)closeCurrent(false);
 }

 function onCompositionEnd(){
  composing=false;
  schedule();
 }

 function onSelectionChange(){
  if(disposed||!content.isConnected||document.activeElement!==content)return;
  schedule();
 }

 function onBlur(){
  composing=false;
  dismissed=null;
  if(context)closeCurrent(false);
 }

 function onPointerDown(event){
  const option=event.target.closest?event.target.closest('[role="option"]'):null;
  if(!option||!popup.contains(option))return;
  event.preventDefault();
  choose(option.dataset.id);
 }

 content.addEventListener('keydown',onKeydown);
 content.addEventListener('input',onInput);
 content.addEventListener('compositionstart',onCompositionStart);
 content.addEventListener('compositionend',onCompositionEnd);
 content.addEventListener('compositioncancel',onCompositionEnd);
 content.addEventListener('focus',schedule);
 content.addEventListener('blur',onBlur);
 document.addEventListener('selectionchange',onSelectionChange);
 popup.addEventListener('pointerdown',onPointerDown);

 function dispose(){
  if(disposed)return;
  disposed=true;
  resetContext(true);
  content.removeEventListener('keydown',onKeydown);
  content.removeEventListener('input',onInput);
  content.removeEventListener('compositionstart',onCompositionStart);
  content.removeEventListener('compositionend',onCompositionEnd);
  content.removeEventListener('compositioncancel',onCompositionEnd);
  content.removeEventListener('focus',schedule);
  content.removeEventListener('blur',onBlur);
  document.removeEventListener('selectionchange',onSelectionChange);
  popup.removeEventListener('pointerdown',onPointerDown);
  popup.remove();
 }

 return {popup,choose,dispose};
}
