import {mountComposer} from '../src/app.mjs';
import {suggestPeople} from '../src/directory.mjs';
import {settle,caret,input} from '../task_support/world.mjs';

// Mounts the real composer, drives one IME composition over a styled @token,
// then confirms 李明 from the inline candidates.
export async function runDemo(document){
 const window=document.defaultView;
 const host=document.createElement('main');
 document.body.append(host);
 let requests=0;
 const suggest=(query,options)=>{requests++;return suggestPeople(query,options);};
 const app=mountComposer(host,{html:'<div>hello <b>@l</b><i>i</i>! <u>tail</u></div>',suggest});
 app.content.focus();
 const candidate=app.content.querySelector('i').firstChild;
 app.content.dispatchEvent(new window.CompositionEvent('compositionstart',{bubbles:true,data:''}));
 caret(window,candidate,1);
 candidate.data='in';
 input(window,app.content,{data:'lin',inputType:'insertCompositionText',isComposing:true});
 await settle();
 candidate.data='i';
 app.content.dispatchEvent(new window.CompositionEvent('compositionend',{bubbles:true,data:'li'}));
 input(window,app.content,{data:'li',inputType:'insertFromComposition'});
 caret(window,candidate,1);
 await settle();
 const mentionId='li';
 if(app.choose(mentionId)!==true)throw new Error('inline mention was not ready');
 return {text:app.content.textContent,mentionId,requests};
}
