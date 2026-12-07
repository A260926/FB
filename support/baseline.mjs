import assert from 'node:assert/strict';
import { app } from '../index.js';
import { onClick } from '../packages/events/index.js';

// packages/events uses global native-event functions; Node's real EventTarget supplies them.
// This targeted baseline deliberately omits view/DOM rendering.
const native = new EventTarget();
const registrations = [];
globalThis.addEventListener = (type, listener) => { registrations.push('add:' + type); native.addEventListener(type, listener); };
globalThis.removeEventListener = (type, listener) => { registrations.push('remove:' + type); native.removeEventListener(type, listener); };
const life = [];
let livePayload;
const Track = (_, payload) => {
  life.push('start:' + payload.channel);
  livePayload = payload;
  return () => life.push('stop:' + payload.channel);
};
const Increment = state => ({ ...state, count: state.count + 1 });
const dispatch = app({
  init: { count: 0, enabled: true, channel: 'panel-a', label: 'old', tracking: true },
  subscriptions: state => [state.enabled && onClick(Increment), state.tracking && [Track, { channel: state.channel, action: () => state.label }]],
});
const stateNow = () => { let captured; dispatch(state => { captured = state; return state; }); return captured; };
native.dispatchEvent(new Event('click'));
assert.equal(stateNow().count, 1);
assert.deepEqual(life, ['start:panel-a']);
const oldPayload = livePayload;
dispatch(state => ({ ...state, label: 'new' }));
assert.equal(livePayload, oldPayload);
assert.equal(livePayload.action(), 'new');
assert.deepEqual(life, ['start:panel-a']);
console.log('APP_EVENT_OK count=1 callback=new payload=retained');
dispatch(state => ({ ...state, enabled: false }));
native.dispatchEvent(new Event('click'));
assert.equal(stateNow().count, 1);
dispatch(state => ({ ...state, channel: 'panel-b' }));
assert.deepEqual(life, ['start:panel-a', 'stop:panel-a', 'start:panel-b']);
dispatch(state => ({ ...state, enabled: true }));
native.dispatchEvent(new Event('click'));
assert.equal(stateNow().count, 2);
dispatch(state => ({ ...state, enabled: false, tracking: false }));
assert.deepEqual(registrations, ['add:click', 'remove:click', 'add:click', 'remove:click']);
assert.deepEqual(life, ['start:panel-a', 'stop:panel-a', 'start:panel-b', 'stop:panel-b']);
console.log('APP_SUBSCRIPTION_OK count=2 starts=2 stops=2 native-adds=2 native-removes=2');
