import {world,settle,caret,input} from '../task_support/world.mjs';
import {mountComposer} from '../src/app.mjs';
import {suggestPeople} from '../src/directory.mjs';

const deferred=()=>{const calls=[];const suggest=(query,{signal}={})=>new Promise((resolve,reject)=>calls.push({query,signal,resolve,reject}));return {calls,suggest};};
const key=(window,props)=>new window.KeyboardEvent('keydown',{bubbles:true,cancelable:true,...props});
const comp=(window,type,data='')=>new window.CompositionEvent(type,{bubbles:true,data});

// ---------- composition group ----------
const compositionEndBeforeInput=async check=>{
 const w=world();try{
  const {calls,suggest}=deferred();
  const app=mountComposer(w.host,{html:'<div>hello <b>@l</b><i>i</i>! <u>tail</u></div>',suggest});
  app.content.focus();
  const candidate=app.content.querySelector('i').firstChild;
  app.content.dispatchEvent(comp(w.window,'compositionstart'));
  caret(w.window,candidate,1);candidate.data='in';
  input(w.window,app.content,{data:'lin',inputType:'insertCompositionText',isComposing:true});
  await settle();
  check(calls.length===0,'composition text never queries');
  for(const props of [{key:'Enter',isComposing:true},{key:'ArrowDown',keyCode:229},{key:'Escape',isComposing:true}]){
   const event=key(w.window,props);app.content.dispatchEvent(event);
   check(event.defaultPrevented===false,'IME key stays with the input method');
  }
  check(app.popup.hidden===true,'no popup while composing');
  candidate.data='i';
  app.content.dispatchEvent(comp(w.window,'compositionend','li'));
  input(w.window,app.content,{data:'li',inputType:'insertFromComposition'});
  caret(w.window,candidate,1);
  await settle();
  check(calls.length===1,'single query after compositionend');
  check(calls[0].query==='li','query uses the real DOM text');
  calls[0].resolve([{id:'li',label:'李明'}]);await settle();
  check(app.choose('li')===true,'mention confirmed after composition');
  check(app.content.textContent==='hello @李明 ! tail','composed mention replaces only the token');
  app.dispose();
 }finally{await w.close();}
};

const compositionInputBeforeEnd=async check=>{
 const w=world();try{
  const {calls,suggest}=deferred();
  const app=mountComposer(w.host,{html:'<div><b>@l</b><i>i</i></div>',suggest});
  app.content.focus();
  const candidate=app.content.querySelector('i').firstChild;
  app.content.dispatchEvent(comp(w.window,'compositionstart'));
  caret(w.window,candidate,1);candidate.data='in';
  input(w.window,app.content,{data:'lin',inputType:'insertCompositionText',isComposing:true});
  await settle();
  check(calls.length===0,'no query during composition');
  // Final input arrives before compositionend in this browser sequence.
  candidate.data='i';
  input(w.window,app.content,{data:'li',inputType:'insertFromComposition',isComposing:false});
  app.content.dispatchEvent(comp(w.window,'compositionend','li'));
  caret(w.window,candidate,1);
  await settle();
  check(calls.length===1,'input-before-end still scans exactly once');
  check(calls[0].query==='li','query rebuilt from DOM, not event.data');
  app.dispose();
 }finally{await w.close();}
};

const compositionCancelAnd229=async check=>{
 const w=world();try{
  const {calls,suggest}=deferred();
  const app=mountComposer(w.host,{html:'<div>@li</div>',suggest});
  app.content.focus();
  const text=app.content.firstChild.firstChild;
  app.content.dispatchEvent(comp(w.window,'compositionstart'));
  caret(w.window,text,3);
  input(w.window,app.content,{data:'li',inputType:'insertCompositionText',isComposing:true});
  const enter=key(w.window,{key:'Enter',keyCode:229});
  const down=key(w.window,{key:'ArrowDown',isComposing:true});
  const escape=key(w.window,{key:'Escape',keyCode:229});
  app.content.dispatchEvent(enter);app.content.dispatchEvent(down);app.content.dispatchEvent(escape);
  check(!enter.defaultPrevented&&!down.defaultPrevented&&!escape.defaultPrevented,'229/composing keys are not captured');
  check(calls.length===0&&app.popup.hidden,'composition freezes candidate behavior');
  // IME cancel: the DOM is restored, then scanning follows the real caret again.
  app.content.dispatchEvent(comp(w.window,'compositioncancel'));
  caret(w.window,text,3);
  await settle();
  check(calls.length===1&&calls[0].query==='li','cancel falls back to the restored DOM context');
  app.dispose();
 }finally{await w.close();}
};

// ---------- async group ----------
const outOfOrderResponses=async check=>{
 const w=world();try{
  const {calls,suggest}=deferred();
  const app=mountComposer(w.host,{html:'<div>@li</div><div>@li</div>',suggest});
  app.content.focus();
  const one=app.content.children[0].firstChild,two=app.content.children[1].firstChild;
  caret(w.window,one,3);input(w.window,app.content);await settle();
  const first=calls.at(-1);
  caret(w.window,two,3);await settle();
  const second=calls.at(-1);
  check(first!==second,'moving to an identical token starts a new context');
  check(first.signal.aborted===true,'old request is aborted');
  first.resolve([{id:'old',label:'旧'}]);await settle();
  check(![...app.popup.querySelectorAll('[role="option"]')].some(o=>o.dataset.id==='old'),'late response never renders');
  check(app.choose('old')===false,'stale id cannot be confirmed');
  second.resolve([{id:'new',label:'新'}]);await settle();
  check(app.choose('new')===true,'fresh response confirms at the new caret');
  check(app.content.children[0].textContent==='@li','first paragraph untouched');
  check(app.content.children[1].textContent==='@新 ','only the active paragraph is replaced');
  app.dispose();
 }finally{await w.close();}
};

const rejectedSuggest=async check=>{
 const w=world();try{
  let fail=true;const seen=[];
  const suggest=query=>{seen.push(query);if(fail)return Promise.reject(new Error('boom'));return Promise.resolve([{id:'li',label:'李明'}]);};
  const app=mountComposer(w.host,{html:'<div>@li</div>',suggest});
  app.content.focus();
  const text=app.content.firstChild.firstChild;
  caret(w.window,text,3);await settle();
  check(seen.length===1,'failed request still counts as one attempt');
  check(app.popup.hidden===false,'popup stays available to show the error state');
  check(app.choose('li')===false,'nothing confirms after failure');
  check(app.content.textContent==='@li','rejection never edits the body');
  fail=false;
  const escape=key(w.window,{key:'Escape'});app.content.dispatchEvent(escape);
  text.data='@lin';caret(w.window,text,4);await settle();
  check(seen.length===2,'a changed query retries the service after recovery');
  check(app.choose('li')===true,'recovery after failure works');
  app.dispose();
 }finally{await w.close();}
};

const chooseReadiness=async check=>{
 const w=world();try{
  const {calls,suggest}=deferred();
  const app=mountComposer(w.host,{html:'<div>@li</div>',suggest});
  app.content.focus();
  const text=app.content.firstChild.firstChild;
  caret(w.window,text,3);await settle();
  check(app.choose('li')===false,'choose before results are ready returns false');
  calls[0].resolve([{id:'li',label:'李明'},{id:'lin',label:'林岚'}]);await settle();
  check(app.choose('nope')===false,'unknown id returns false');
  check(app.choose('li')===true,'valid id confirms once');
  check(app.choose('li')===false,'the same candidate cannot confirm twice');
  app.dispose();
 }finally{await w.close();}
};

const rerenderInvalidates=async check=>{
 const w=world();try{
  const {calls,suggest}=deferred();
  const app=mountComposer(w.host,{html:'<div>@li</div>',suggest});
  app.content.focus();
  const text=app.content.firstChild.firstChild;
  caret(w.window,text,3);await settle();
  calls[0].resolve([{id:'li',label:'李明'}]);await settle();
  const html=app.content.innerHTML;
  app.content.innerHTML=html; // identical markup, but every DOM position is now fresh
  check(app.choose('li')===false,'re-rendered identical HTML invalidates the old range');
  check(app.content.textContent==='@li','invalid context never writes');
  app.dispose();
 }finally{await w.close();}
};

// ---------- range group ----------
const styledPartialReplacement=async check=>{
 const w=world();try{
  const {calls,suggest}=deferred();
  const app=mountComposer(w.host,{html:'<div>hello <b>@l</b><i>i</i>! <u>tail</u></div>',suggest});
  app.content.focus();
  const paragraph=app.content.firstChild;
  const prefix=paragraph.firstChild,tail=paragraph.querySelector('u');
  let tailClicks=0;tail.addEventListener('click',()=>tailClicks++);
  const candidate=paragraph.querySelector('i').firstChild;
  caret(w.window,candidate,1);input(w.window,app.content);await settle();
  check(calls[0].query==='li','query crosses b/i formatting nodes');
  calls[0].resolve([{id:'li',label:'李明'}]);await settle();
  check(app.choose('li')===true,'partial token replaced');
  check(paragraph.firstChild===prefix,'text outside the range keeps its node identity');
  check(paragraph.querySelector('u')===tail,'formatting node outside the range is preserved');
  tail.dispatchEvent(new w.window.MouseEvent('click',{bubbles:true}));
  check(tailClicks===1,'listeners on preserved nodes survive');
  check(!paragraph.querySelector('b')&&!paragraph.querySelector('i'),'empty formatting wrappers are cleaned');
  const chip=paragraph.querySelector('.mention');
  check(chip&&chip.getAttribute('contenteditable')==='false'&&chip.dataset.mentionId==='li','mention chip is non-editable and carries the id');
  check(chip.textContent==='@李明','label is literal text, not HTML');
  check(chip.nextSibling.nodeType===3&&chip.nextSibling.data===' ','an ASCII space follows the chip');
  const sel=w.window.getSelection();
  check(sel.anchorNode===chip.nextSibling&&sel.anchorOffset===1,'caret lands after the trailing space');
  check(app.preview.textContent===app.content.innerHTML,'preview mirrors the new DOM');
  app.dispose();
 }finally{await w.close();}
};

const triggerBoundaries=async check=>{
 const w=world();try{
  const queries=[];
  const suggest=async query=>{queries.push(query);return [];};
  const app=mountComposer(w.host,{html:'<div>mail a@b here</div><div>@x</div><div>word @ok</div><div><code>@c</code> after</div><div><a href="#">@a</a>end</div><div>@</div><div>@l<br>i</div><div>mid@word</div>',suggest});
  app.content.focus();
  const blocks=app.content.children;
  const hidden=()=>app.popup.hidden;
  caret(w.window,blocks[0].firstChild,blocks[0].firstChild.data.length);await settle();
  check(hidden()&&!queries.includes('b'),'email @ never triggers');
  caret(w.window,blocks[1].firstChild,2);await settle();
  check(queries.at(-1)==='x','@ at block start triggers');
  caret(w.window,blocks[2].firstChild,blocks[2].firstChild.data.length);await settle();
  check(queries.at(-1)==='ok','@ after whitespace triggers');
  caret(w.window,blocks[3].lastChild,0);await settle();
  check(hidden(),'code content is not crossed');
  caret(w.window,blocks[4].lastChild,0);await settle();
  check(hidden(),'link content is not crossed');
  caret(w.window,blocks[5].firstChild,1);await settle();
  check(queries.at(-1)==='','empty query still searches');
  caret(w.window,blocks[6].lastChild,1);await settle();
  check(hidden(),'a line break cannot be crossed');
  const mid=blocks[7].firstChild;
  caret(w.window,mid,4);await settle(); // caret between "wor" and "d"
  check(hidden(),'caret in the middle of a word does not open');
  app.dispose();
 }finally{await w.close();}
};

const keyboardAndPointer=async check=>{
 const w=world();try{
  const people=[{id:'li',label:'李明'},{id:'lin',label:'林岚'},{id:'wang',label:'王青'}];
  const app=mountComposer(w.host,{html:'<div>@l</div>',suggest:async()=>people});
  app.content.focus();
  const text=app.content.firstChild.firstChild;
  caret(w.window,text,2);await settle();await settle();
  const options=()=>[...app.popup.querySelectorAll('[role="option"]')];
  check(options().length===3&&options()[0].getAttribute('aria-selected')==='true','first option is active when ready');
  app.content.dispatchEvent(key(w.window,{key:'ArrowDown'}));
  check(app.content.getAttribute('aria-activedescendant')===options()[1].id,'arrow down moves activation');
  app.content.dispatchEvent(key(w.window,{key:'ArrowDown'}));
  app.content.dispatchEvent(key(w.window,{key:'ArrowDown'}));
  check(options()[0].getAttribute('aria-selected')==='true','activation wraps around');
  app.content.dispatchEvent(key(w.window,{key:'ArrowUp'}));
  check(options()[2].getAttribute('aria-selected')==='true','arrow up wraps to the end');
  const escape=key(w.window,{key:'Escape'});app.content.dispatchEvent(escape);
  check(escape.defaultPrevented&&app.popup.hidden,'escape closes the popup');
  caret(w.window,text,2);await settle();
  check(app.popup.hidden,'same context stays dismissed after selectionchange');
  text.data='@li';caret(w.window,text,3);await settle();
  check(!app.popup.hidden,'changing the query context reopens');
  const pointer=new w.window.PointerEvent('pointerdown',{bubbles:true,cancelable:true});
  options()[0].dispatchEvent(pointer);
  check(pointer.defaultPrevented,'pointer selection prevents focus loss');
  check(!!app.content.querySelector('.mention'),'pointer confirms a candidate');
  app.dispose();
 }finally{await w.close();}
};

const multiInstance=async check=>{
 const w=world();try{
  const a=deferred(),b=deferred();
  const hostA=w.document.createElement('main');w.document.body.append(hostA);
  const appA=mountComposer(hostA,{html:'<div>@li</div>',suggest:a.suggest});
  const hostB=w.document.createElement('main');w.document.body.append(hostB);
  const appB=mountComposer(hostB,{html:'<div>@li</div>',suggest:b.suggest});
  appA.content.focus();
  caret(w.window,appA.content.firstChild.firstChild,3);await settle();
  appB.content.focus();
  caret(w.window,appB.content.firstChild.firstChild,3);await settle();
  check(a.calls[0].signal.aborted===true,'blurring an editor aborts its request');
  check(b.calls.length===1&&appA.popup.hidden&&!appB.popup.hidden,'instances keep isolated popup state');
  b.calls[0].resolve([{id:'li',label:'李明'}]);await settle();
  check(appA.choose('li')===false,'the other editor cannot confirm this candidate');
  check(appB.choose('li')===true,'the focused editor confirms its own candidate');
  appA.dispose();
  check(!!appB.content.querySelector('.mention'),'disposing one instance leaves the other intact');
  check(hostB.isConnected&&appB.popup.isConnected,'neighbor DOM and popup are not removed');
  check(typeof appB.choose==='function','disposed instance does not corrupt neighbors');
  appB.dispose();
 }finally{await w.close();}
};

const realDirectoryIntegration=async check=>{
 const w=world();try{
  let requests=0;
  const suggest=(query,opts)=>{requests++;return suggestPeople(query,opts);};
  const app=mountComposer(w.host,{html:'<div>hi @</div>',suggest});
  app.content.focus();
  caret(w.window,app.content.firstChild.firstChild,4);await settle();
  check(requests===1,'empty query hits the real directory once');
  const options=[...app.popup.querySelectorAll('[role="option"]')];
  check(options.map(o=>o.dataset.id).join(',')==='li,lin,wang','service order and ids are preserved');
  check(app.content.getAttribute('aria-expanded')==='true'&&app.content.getAttribute('aria-controls')===app.popup.id,'combobox ARIA is wired');
  check(app.popup.getAttribute('role')==='listbox'&&options.every(o=>o.getAttribute('role')==='option'&&o.dataset.id),'listbox/option ARIA');
  check(app.choose('wang')===true,'real person can be mentioned');
  check(app.content.textContent==='hi @王青 ','mention text and trailing space');
  app.dispose();
 }finally{await w.close();}
};

export const cases=[
 {group:'composition',name:'compositionend-before-final-input',run:compositionEndBeforeInput},
 {group:'composition',name:'final-input-before-compositionend',run:compositionInputBeforeEnd},
 {group:'composition',name:'composition-cancel-and-229-keys',run:compositionCancelAnd229},
 {group:'async',name:'out-of-order-responses',run:outOfOrderResponses},
 {group:'async',name:'rejected-suggest-is-contained',run:rejectedSuggest},
 {group:'async',name:'choose-readiness-and-duplicate',run:chooseReadiness},
 {group:'async',name:'identical-rerender-invalidates-range',run:rerenderInvalidates},
 {group:'range',name:'cross-style-partial-replacement',run:styledPartialReplacement},
 {group:'range',name:'trigger-boundaries',run:triggerBoundaries},
 {group:'range',name:'keyboard-cycle-and-pointer',run:keyboardAndPointer},
 {group:'range',name:'multi-instance-isolation',run:multiInstance},
 {group:'range',name:'real-directory-and-aria',run:realDirectoryIntegration}
];
