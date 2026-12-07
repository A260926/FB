import assert from 'node:assert/strict';
// A tiny event/element environment for the production headless renderer.
// It does not emulate browser layout, rendering, hit-testing or focus.
class Target extends EventTarget {
  constructor(id) { super(); this.id=id; this.isConnected=true; }
  contains(other) { return other === this; }
}
const targets=new Map(['a','b','c'].map(id=>[id,new Target(id)]));
const body=new Target('body');
const frameQueue=new Map(); let frame=0;
globalThis.Element=Target;
globalThis.Node=Target;
globalThis.document={body,documentElement:new Target('html'),activeElement:body,querySelector:selector=>targets.get(selector.slice(1))||null};
globalThis.window=Object.assign(new EventTarget(),{setTimeout,clearTimeout,requestAnimationFrame:callback=>{frameQueue.set(++frame,callback);return frame;},cancelAnimationFrame:id=>frameQueue.delete(id)});
globalThis.MutationObserver=class { constructor(callback) { this.callback=callback; } observe() {} disconnect() {} };
const { driver }=await import('../src/headless.ts');
const trace=[];
const a=driver({animate:false,steps:[{element:'#a',popover:{title:'A'}},{element:'#b',popover:{title:'B'}}],onHighlighted:(element,step)=>trace.push('highlight:'+element.id),onDestroyed:(element,step,opts)=>trace.push('destroy:'+opts.reason)});
a.drive(); await Promise.resolve();
assert.equal(a.isActive(),true);
assert.equal(a.getActiveIndex(),0);
assert.equal(a.getActiveElement(),targets.get('a'));
a.moveNext(); await Promise.resolve();
assert.equal(a.getActiveIndex(),1);
assert.equal(a.getPreviousElement(),targets.get('a'));
assert.equal(a.getActiveElement(),targets.get('b'));
assert.deepEqual(trace,['highlight:a','highlight:b']);
console.log('HEADLESS_REAL_ENGINE_ADVANCES_AND_PRESERVES_PREVIOUS_TARGET');
const b=driver({animate:false,steps:[{element:'#c',popover:{title:'C'}}]});
b.drive(); await Promise.resolve();
assert.equal(a.isActive(),false);
assert.equal(a.getActiveIndex(),undefined);
assert.equal(b.getActiveElement(),targets.get('c'));
assert.equal(trace.at(-1),'destroy:replaced');
console.log('INDEPENDENT_DRIVER_REPLACES_ACTIVE_PARENT_WITHOUT_RESUME');
b.moveNext();
assert.equal(b.isActive(),false);
assert.equal(frameQueue.size,0);
const { driver: domDriver }=await import('../src/driver.ts');
assert.equal(domDriver({ steps: [] }).isActive(), false);
console.log('CHECK_BASELINE_OK');
