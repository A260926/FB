const test = require('node:test');
const assert = require('node:assert/strict');
const { load } = require('./runtime.cjs');
test('upstream touch drag: displacement, delta, movement and end', () => {
  const { Gesto, element, win, touch } = load();
  const g = new Gesto(element, { container: win, events: ['touch'] });
  const events = [];
  g.on('dragStart', e => events.push(['start', e.distX, e.distY]));
  g.on('drag', e => events.push(['move', e.deltaX, e.deltaY, e.distX, e.distY]));
  g.on('dragEnd', e => events.push(['end', e.distX, e.distY, e.isDrag]));
  touch('touchstart', [[1, 10, 20]]);
  touch('touchmove', [[1, 30, 25]]);
  touch('touchmove', [[1, 45, 30]]);
  touch('touchend', [], [[1, 45, 30]]);
  assert.deepEqual(events, [
    ['start', 0, 0], ['move', 20, 5, 20, 5], ['move', 15, 5, 35, 10], ['end', 35, 10, true],
  ]);
  assert.equal(g.isFlag(), false);
  assert.equal((win.listeners.get('touchmove') || []).length, 0);
  g.unset();
});
test('upstream touch pinch: scale, distance, center and keepDragging', () => {
  const { Gesto, element, win, touch } = load();
  const g = new Gesto(element, { container: win, events: ['touch'], keepDragging: true, pinchThreshold: Infinity });
  const events = [];
  g.on('pinchStart', e => events.push(['start', e.clientX, e.clientY]));
  g.on('pinch', e => events.push(['move', e.scale, e.distance, e.clientX, e.clientY]));
  g.on('pinchEnd', e => events.push(['end', e.isPinch]));
  touch('touchstart', [[1, 0, 0], [2, 20, 0]]);
  touch('touchmove', [[1, 0, 0], [2, 40, 0]]);
  touch('touchend', [[1, 0, 0]], [[2, 40, 0]]);
  assert.equal(g.isFlag(), true);
  touch('touchmove', [[1, 5, 0]]);
  touch('touchend', [], [[1, 5, 0]]);
  assert.deepEqual(events, [['start', 10, 0], ['move', 2, 40, 20, 0], ['end', true]]);
  assert.equal(g.isFlag(), false);
  g.unset();
});
