import {mountDesk} from '../app/desk.mjs';

// This observes the example's production calls. It does not implement async cut.
export function verifyPhase(check, actual, expected) {
 for (const [key,value] of Object.entries(expected)) check(actual[key],value,'example '+key);
}

export async function observeExample({example,root,check,mount=mountDesk}) {
 const token=Array.from(crypto.getRandomValues(new Uint8Array(6)),n=>n.toString(16).padStart(2,'0')).join('');
 const word='bravo_'+token,tail='charlie_'+token,editPrefix='edit_'+token+' ';
 const html='<div>Alpha <strong>'+word+'</strong> '+tail+'</div><div>Second line</div>';
 const before='Alpha '+word+' '+tail+'\nSecond line\n',after='Alpha  '+tail+'\nSecond line\n';
 const range=[6,6+word.length],start=before.indexOf(tail),waitingRange=[start,start+tail.length];
 let realDesk,facade,mounts=0,current;
 const onClick=event=>{
  const button=event.target.closest?.('button[data-example-action]');
  if(button&&root.contains(button)&&current)current.clicks.push(button.dataset.exampleAction);
 };
 root.addEventListener('click',onClick,true);
 const results=[];
 try {
  const mounted=await example.mountExample(root,{html,mountDesk:async(host,options={})=>{
   if(++mounts!==1)throw Error('example must mount exactly one production desk');
   if(!root.contains(host))throw Error('example desk must be inside example root');
   if(typeof options.write!=='function')throw Error('example must supply a pending clipboard writer');
   realDesk=await mount(host,{...options,html,write:payload=>{
    if(!current)throw Error('example write outside scenario');
    const record={payload:{...payload},state:'pending'};current.writes.push(record);
    try {
     const value=options.write(payload);
     Promise.resolve(value).then(()=>{record.state='fulfilled';},error=>{record.state='rejected';record.error=error;});
     return value;
    }catch(error){record.state='rejected';record.error=error;throw error;}
   }});
   // Return a facade before the example registers its buttons, so its cut
   // action necessarily goes through the observed real production method.
   facade={...realDesk,cut(...args){
    if(!current)throw Error('example cut outside scenario');
    const call={state:'pending'};current.calls.push(call);
    let value;
    try {value=realDesk.cut(...args);}catch(error){call.state='rejected';call.error=error;throw error;}
    call.done=Promise.resolve(value).then(result=>{call.state='fulfilled';call.result=result;},error=>{call.state='rejected';call.error=error;});
    return value;
   }};
   return facade;
  }});
  if(mounts!==1||mounted?.desk!==facade||!realDesk?.element?.isConnected)throw Error('example must return its observed production desk');
  for(const action of ['cut','approve','reject'])if(!root.querySelector('button[data-example-action="'+action+'"]'))throw Error('missing example button '+action);
  const editor=realDesk.editor;
  for(const kind of ['cut','copied','rejected']) {
   editor.loadHTML(html);realDesk.element.focus();editor.setSelectedRange(range);
   current={calls:[],writes:[],clicks:[]};let phase=0;
   const checkpoint=async name=>{
    if(name!==['start','pending','settled'][phase])throw Error('example checkpoint order');
    // The fixed observer clicks the actual UI. runExample is suspended while
    // an approval/rejection is awaited, so a dummy button plus a direct call
    // after .click() cannot stand in for a functioning button handler.
    if(name==='start')root.querySelector('button[data-example-action="cut"]').click();
    const call=current.calls[0],write=current.writes[0];
    const snapshot={calls:current.calls.length,writes:current.writes.length,
     clicks:[...current.clicks],cutState:call?.state,writeState:write?.state,
     controllerState:realDesk.cutter?.state(),text:editor.getDocument().toString(),
     selection:Array.from(editor.getSelectedRange()),payloadKeys:Object.keys(write?.payload??{}).sort(),
     plain:write?.payload['text/plain'],rich:write?.payload['text/html']?.includes('<strong>'+word+'</strong>'),
     connected:realDesk.element.isConnected&&root.contains(realDesk.element)};
    const common={calls:1,writes:1,payloadKeys:['text/html','text/plain'],plain:word,rich:true,connected:true};
    if(name==='start') {
     verifyPhase(check,snapshot,{...common,clicks:['cut'],cutState:'pending',writeState:'pending',controllerState:'writing',text:before,selection:range});
    }else if(name==='pending') {
     verifyPhase(check,snapshot,{...common,clicks:['cut'],cutState:'pending',writeState:'pending',controllerState:'writing',
      text:kind==='copied'?editPrefix+before:before,...(kind!=='copied'?{selection:waitingRange}:{})});
    }else {
     if(!call?.done)throw Error('example never invoked production cut');
     root.querySelector('button[data-example-action="'+(kind==='rejected'?'reject':'approve')+'"]').click();
     await call.done;
     snapshot.calls=current.calls.length;snapshot.writes=current.writes.length;snapshot.clicks=[...current.clicks];
     snapshot.cutState=call.state;snapshot.writeState=write.state;snapshot.controllerState=realDesk.cutter.state();
     snapshot.text=editor.getDocument().toString();snapshot.selection=Array.from(editor.getSelectedRange());
     verifyPhase(check,snapshot,{...common,clicks:['cut',kind==='rejected'?'reject':'approve'],controllerState:'idle',
      cutState:kind==='rejected'?'rejected':'fulfilled',writeState:kind==='rejected'?'rejected':'fulfilled',
      text:kind==='cut'?after:kind==='copied'?editPrefix+before:before,
      ...(kind==='cut'?{selection:waitingRange.map(n=>n-word.length)}:kind==='rejected'?{selection:waitingRange}:{})});
     if(kind==='rejected') {
      check(call.error===write.error,true,'example propagates actual write rejection');
      check(write.error?.message,'ExampleDenied','example rejection message');
     }else {
      check(call.result?.status,kind,'example actual production result');
      if(kind==='copied')check(call.result?.reason,'edited','example edited qualification');
      else check(call.result?.range,range,'example actual deleted range');
     }
     results.push({scenario:kind,plain:write.payload['text/plain'],before,after:snapshot.text,
      status:kind==='rejected'?'rejected':call.result.status,selection:snapshot.selection});
    }
    phase++;
   };
   // The returned value is deliberately ignored. Assertions and report values
   // above come from the writer, production promise and real editor instead.
   await example.runExample({check,mounted,root,scenario:{kind,range:[...range],waitingRange:[...waitingRange],editPrefix},checkpoint});
   if(phase!==3)throw Error('example did not complete start/pending/settled observation');
   verifyPhase(check,{text:editor.getDocument().toString(),selection:Array.from(editor.getSelectedRange()),
    calls:current.calls.length,writes:current.writes.length,connected:realDesk.element.isConnected&&root.contains(realDesk.element)},
   {text:results.at(-1).after,selection:results.at(-1).selection,calls:1,writes:1,connected:true});
  }
  return {scenario:'async-cut',observed:true,runs:results};
 }finally {
  root.removeEventListener('click',onClick,true);
  realDesk?.dispose();root.replaceChildren();
 }
}
