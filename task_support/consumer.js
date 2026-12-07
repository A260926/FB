import {mount,key} from '/app/workbench.js';

// Keep event references: defaultPrevented is final only after dispatch returns.
export function observeKeydowns(target) {
  const events=[];
  const listener=event=>events.push(event);
  target.addEventListener('keydown',listener);
  return {events,stop(){target.removeEventListener('keydown',listener);}};
}
export function checkReplay(check,events,original,target) {
  check('consumer',events.length,2,'one original event and exactly one replay');
  check('consumer',events[0]===original,true,'original event kept separately');
  const replay=events[1];
  check('consumer',replay!==original,true,'replay is a distinct event');
  check('consumer',replay.target===target,true,'replay reaches original input');
  check('consumer',[replay.keyCode,replay.ctrlKey,replay.defaultPrevented],[85,true,false],'replay preserves key and propagates unconsumed');
}
export async function run(check) {
  const host=document.createElement('div');document.body.append(host);
  const w=mount(host);const calls=[];let observed;
  try {
    w.registry.addCommand('low',{execute:()=>calls.push('low')});
    w.registry.addCommand('high',{isEnabled:()=>false,execute:()=>calls.push('high')});
    w.registry.addKeyBinding({command:'low',keys:['Ctrl J'],selector:'.field'});
    w.registry.addKeyBinding({command:'high',keys:['Ctrl J'],selector:'#left'});
    const e=key(w.left,'J');await Promise.resolve();
    check('consumer',calls,['low'],'disabled specific binding falls back');
    check('consumer',e.defaultPrevented,true,'enabled fallback consumes');

    let enabled=true;
    w.registry.addCommand('long',{isEnabled:()=>enabled,execute:()=>calls.push('long')});
    w.registry.addKeyBinding({command:'long',keys:['Ctrl U','Ctrl L'],selector:'.field'});
    observed=observeKeydowns(w.left);
    const original=key(w.left,'U');
    check('consumer',original.defaultPrevented,true,'original prefix was intercepted');
    check('consumer',observed.events.length,1,'only the original event before invalidation');
    enabled=false;w.registry.notifyCommandChanged('long');
    // Notification must settle before returning, not in a later microtask.
    checkReplay(check,observed.events,original,w.left);
    check('consumer',calls,['low'],'invalidation does not execute disabled command');
    await new Promise(resolve=>setTimeout(resolve,1200));
    checkReplay(check,observed.events,original,w.left);
    check('consumer',calls,['low'],'old timeout cannot execute after invalidation');
  } finally {
    observed?.stop();w.dispose();host.remove();
  }
}
