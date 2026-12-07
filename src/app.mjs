import {suggestPeople} from './directory.mjs';import {lookupPeople} from './people-search.mjs';
import {createMentions} from './mentions.mjs';
export function mountComposer(host,{html='',suggest=suggestPeople}={}) {
 const document=host.ownerDocument;
 const shell=document.createElement('section'),preview=document.createElement('pre'),lookup=document.createElement('input'),button=document.createElement('button'),results=document.createElement('ul');
 lookup.placeholder='查找人员';button.type='button';button.textContent='查找';host.append(shell,preview,lookup,button,results);
 const element=document.defaultView.pell.init({element:shell,actions:['bold','italic'],onChange:value=>{preview.textContent=value;}});
 const content=element.content;content.innerHTML=html;preview.textContent=html;
 const syncPreview=()=>{preview.textContent=content.innerHTML;};
 const mentions=createMentions({host,content,suggest,onCommit:syncPreview});
 const app={content,preview,search:lookup,results,popup:mentions.popup,
  lookup(query){return lookupPeople(query,suggest,results);},
  choose(id){return mentions.choose(id);},
  dispose(){mentions.dispose();button.removeEventListener('click',click);content.oninput=null;content.onkeydown=null;host.replaceChildren();}
 };
 const click=()=>{app.lookup(lookup.value).catch(error=>{results.textContent=error.message;});};button.addEventListener('click',click);
 return app;
}
