import assert from 'node:assert/strict';import {world,settle,caret,input} from './world.mjs';import {mountComposer} from '../src/app.mjs';
export async function consume(){const w=world();try{
 const requests=[];const suggest=(query,{signal}={})=>new Promise((resolve,reject)=>requests.push({query,signal,resolve,reject}));
 const app=mountComposer(w.host,{html:'<div>hello <b>@l</b><i>i</i>! <u>tail</u></div>',suggest});app.content.focus();
 const paragraph=app.content.firstChild,prefix=paragraph.firstChild,tail=paragraph.querySelector('u'),candidate=paragraph.querySelector('i').firstChild;
 // Candidate DOM is owned by the browser; this consumer only dispatches observable lifecycle events.
 app.content.dispatchEvent(new w.window.CompositionEvent('compositionstart',{bubbles:true,data:''}));
 caret(w.window,candidate,1);candidate.data='in';input(w.window,app.content,{data:'lin',inputType:'insertCompositionText',isComposing:true});await settle();assert.equal(requests.length,0);
 const enter=new w.window.KeyboardEvent('keydown',{key:'Enter',isComposing:true,bubbles:true,cancelable:true});app.content.dispatchEvent(enter);assert.equal(enter.defaultPrevented,false);
 candidate.data='i';app.content.dispatchEvent(new w.window.CompositionEvent('compositionend',{bubbles:true,data:'li'}));input(w.window,app.content,{data:'li',inputType:'insertFromComposition'});caret(w.window,candidate,1);await settle();
 assert.equal(requests.length,1);assert.equal(requests[0].query,'li');requests[0].resolve([{id:'li',label:'李明'}]);await settle();
 assert.equal(typeof app.choose,'function');assert.equal(app.choose('li'),true);await settle();
 const chip=app.content.querySelector('.mention');assert.ok(chip);assert.equal(chip.getAttribute('contenteditable'),'false');assert.equal(chip.dataset.mentionId,'li');assert.equal(chip.textContent,'@李明');
 assert.equal(app.content.textContent,'hello @李明 ! tail');assert.equal(app.content.firstChild.firstChild,prefix);assert.equal(app.content.querySelector('u'),tail);assert.equal(app.preview.textContent,app.content.innerHTML);assert.equal(app.choose('li'),false);console.log('MENTION_CONSUMER_OK');app.dispose();
 // Same query text at a different caret must not inherit an old result or replacement range.
 const host=w.document.createElement('main');w.document.body.append(host);const other=mountComposer(host,{html:'<div>@li</div><div>@li</div>',suggest});other.content.focus();
 const one=other.content.children[0].firstChild,two=other.content.children[1].firstChild;caret(w.window,one,3);input(w.window,other.content);await settle();const first=requests.at(-1);
 caret(w.window,two,3);await settle();const second=requests.at(-1);assert.notEqual(first,second);assert.equal(first.signal.aborted,true);
 first.resolve([{id:'old',label:'旧'}]);await settle();assert.equal(other.choose('old'),false);
 second.resolve([{id:'new',label:'新'}]);await settle();assert.equal(other.choose('new'),true);assert.equal(other.content.children[0].textContent,'@li');assert.equal(other.content.children[1].textContent,'@新 ');other.dispose();console.log('MENTION_STALE_RANGE_OK');
}finally{await w.close();}}
