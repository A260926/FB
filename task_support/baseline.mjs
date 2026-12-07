import assert from 'node:assert/strict';
import {createTimeline} from '../src/timeline/index.js';
import {createScope} from '../src/scope/index.js';
import {animate} from '../src/animation/index.js';
import {engine} from '../src/engine/index.js';

// Instrumented Animation-shaped object: validates Timeline's production bridge,
// without pretending that Node provides DOM layout or native browser effects.
let pauses = 0;
let cancels = 0;
let time = 0;
const writes = [];
const nativeShape = {
  effect: {getTiming: () => ({duration:1000})},
  pause() { pauses++; },
  cancel() { cancels++; },
  get currentTime() { return time; },
  set currentTime(value) { time = value; writes.push(value); }
};
const tl = createTimeline({autoplay:false});
tl.sync(nativeShape, 100);
assert.equal(pauses, 1);
tl.seek(600, true);
assert.equal(nativeShape.currentTime, 500);
assert.ok(writes.includes(500));
tl.cancel();
assert.equal(cancels, 0);
assert.equal(tl._cancelled, 1);

const object = {x:0};
let completions = 0;
const animation = animate(object, {x:[0,100], duration:1000, ease:'linear', autoplay:false,
  onComplete:() => completions++});
animation.seek(250, true);
assert.equal(object.x, 25);
animation.complete();
assert.equal(object.x, 100);
assert.equal(completions, 1);

let scoped;
const scope = createScope();
scope.add(() => { scoped = createTimeline({autoplay:false}).add({value:0}, {
  value:[0,1], duration:1000, ease:'linear'
}); });
assert.ok(scope.revertibles.includes(scoped));
scope.revert();
assert.equal(scoped._cancelled, 1);
assert.equal(scope.revertibles.length, 0);
engine.pause();
console.log('BASELINE_OK sync_time=500 borrowed_cancel_calls=0 object_quarter=25 object_complete=100 completion_calls=1 scope_cancelled=1');
console.log('BASELINE_SCOPE Node production timeline/animation/scope only; DOM layout and browser WAAPI are not executed.');
