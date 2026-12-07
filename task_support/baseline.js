window.existingChecks = { async existing(check) {
 const get=id=>document.getElementById(id);
 const child=new Mousetrap(get('inner')), parent=new Mousetrap(get('outer'));
 const wait=ms=>new Promise(resolve=>setTimeout(resolve,ms));
 const key=(el,name)=>{const n=name.toUpperCase().charCodeAt(0);const e=new KeyboardEvent('keydown',{key:name,keyCode:n,which:n,bubbles:true,cancelable:true});el.dispatchEvent(e);return e;};
 try {
  const log=[];
  child.bind('g x',()=>log.push('child'),'keydown');
  parent.bind('g x',()=>log.push('parent'),'keydown');
  get('innerA').focus();check(document.activeElement===get('innerA'),'real focus before keys');
  key(get('innerA'),'g');key(get('innerA'),'x');
  check(log.join(',')==='child,parent','current nested event listeners both fire');
  get('innerB').focus();check(document.activeElement===get('innerB'),'browser moved focus');
  browserLog('EXISTING_DOM_ASSERT focus=innerB chain='+log.join(','));
  await wait(30); child.reset();parent.reset();
  let terminal,observed;
  child.bind('a b',e=>{observed=e;return false;},'keydown');
  key(get('innerB'),'a');terminal=key(get('innerB'),'b');
  check(observed===terminal,'callback receives exact DOM event');
  check(terminal.defaultPrevented,'return false cancels DOM default');
  browserLog('EXISTING_SEQUENCE_ASSERT originalEvent=true prevented=true');
  await wait(30);child.reset();parent.reset();
  let calls=0;child.bind('q r',()=>{calls++;},'keydown');
  key(get('innerB'),'q');child.pause();key(get('innerB'),'r');
  check(calls===0,'paused callback does not fire');
  child.unpause();key(get('innerB'),'r');
  check(calls===1,'current pause retains preexisting prefix');
  browserLog('EXISTING_PAUSE_ASSERT blocked=0 resumed='+calls);
  await wait(30);child.reset();parent.reset();calls=0;
  child.bind('t u',()=>{calls++;},'keydown');
  get('innerA').focus();key(get('innerA'),'t');get('innerB').focus();key(get('innerB'),'u');
  check(document.activeElement===get('innerB') && calls===1,'within-container focus allows current sequence');
  browserLog('EXISTING_FOCUS_ASSERT withinContainer='+calls);
 } finally {child.unpause();child.reset();parent.reset();}
}};
