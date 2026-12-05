'use strict';

// Runnable both as `node test/effect-switch.browser.js` (jsdom bootstrap below)
// and through browserify/tape-run in a real browser. Layout and pointer hit
// testing are scripted because jsdom does not implement them; every library
// event path is still driven by real dispatched DOM events.
if (typeof window === 'undefined') {
  // split the module name so browserify does not try to bundle Node-only jsdom
  var JSDOM = require('js' + 'dom').JSDOM;
  var dom = new JSDOM('<!doctype html><html><body></body></html>');
  global.window = dom.window;
  global.document = dom.window.document;
  Object.defineProperty(global, 'navigator', { value: dom.window.navigator, configurable: true });
  global.addEventListener = dom.window.addEventListener.bind(dom.window);
  global.removeEventListener = dom.window.removeEventListener.bind(dom.window);
}

var test = require('tape');
var events = require('./lib/events');
var dragula = require('..');

var win = window;
var doc = document;
var root = doc.documentElement;
var pointer = { x: 0, y: 0, el: null };
var active = null;

// Scripted hit testing, layered over the native implementation: other test
// files keep the real elementFromPoint whenever no scripted target is set.
var nativeElementFromPoint;
if (doc.elementFromPoint) {
  nativeElementFromPoint = doc.elementFromPoint.bind(doc);
} else {
  nativeElementFromPoint = function () { return root; }; // jsdom has no layout engine
}
doc.elementFromPoint = function (x, y) {
  pointer.x = x;
  pointer.y = y;
  if (pointer.el && doc.contains(pointer.el)) {
    return pointer.el;
  }
  return nativeElementFromPoint(x, y);
};

function block (text) {
  var el = doc.createElement('div');
  el.className = 'block';
  el.textContent = text;
  return el;
}

function rect (x, y, width, height) {
  return {
    left: x,
    top: y,
    right: x + width,
    bottom: y + height,
    width: width,
    height: height,
    x: x,
    y: y,
    toJSON: function () { return this; }
  };
}

function stack (container, top, height) {
  // give children scripted, non-overlapping vertical geometry
  Array.prototype.forEach.call(container.children, function (child, i) {
    var y = top + i * height;
    child.getBoundingClientRect = function () {
      return rect(0, y, 200, height);
    };
  });
}

function setup (opts) {
  if (active && active.host && active.host.parentNode) {
    active.host.parentNode.removeChild(active.host);
  }
  pointer.el = null;
  var host = doc.createElement('div');
  host.className = 'effect-switch-host';
  var A = doc.createElement('div');
  var B = doc.createElement('div');
  A.className = 'container';
  B.className = 'container';
  A.id = 'source';
  B.id = 'target';
  var a = block('a');
  var b = block('b');
  var c = block('c');
  var d = block('d');
  var e = block('e');
  A.appendChild(a);
  A.appendChild(b);
  A.appendChild(c);
  B.appendChild(d);
  B.appendChild(e);
  host.appendChild(A);
  host.appendChild(B);
  doc.body.appendChild(host);
  stack(A, 0, 40);
  stack(B, 0, 40);
  var options = opts || {};
  options.containers = [A, B];
  options.mirrorContainer = host; // mirrors stay inside this test's own host
  if (options.copyOnAlt === void 0) {
    options.copyOnAlt = true;
  }
  var drake = dragula(options);
  active = { drake: drake, host: host, A: A, B: B };
  return {
    drake: drake,
    host: host,
    A: A,
    B: B,
    a: a,
    b: b,
    c: c,
    d: d,
    e: e
  };
}

function order (container) {
  return Array.prototype.map.call(container.children, function (el) {
    return el.textContent;
  }).join(',');
}

function mirror () {
  return active.host.querySelector('.gu-mirror');
}

function grab (item, alt) {
  events.raise(item, 'mousedown', { which: 1, altKey: !!alt });
  events.raise(root, 'mousemove', { which: 1, clientX: 10, clientY: 10, altKey: !!alt });
}

function movePointer (el, x, y, alt) {
  pointer.el = el;
  events.raise(root, 'mousemove', { which: 1, clientX: x, clientY: y, altKey: !!alt });
}

function pressAlt () {
  events.raise(win, 'keydown', { altKey: true });
}

function releaseAlt () {
  events.raise(win, 'keyup', { altKey: false });
}

function releaseMouse (el, x, y, alt) {
  pointer.el = el;
  events.raise(root, 'mouseup', { which: 1, clientX: x, clientY: y, altKey: !!alt });
}

function findClone (container, original) {
  var matches = Array.prototype.filter.call(container.children, function (el) {
    return el !== original && el.textContent === original.textContent;
  });
  return matches[0] || null;
}

test('copyOnAlt defaults to off and leaves plain move drags untouched', function (t) {
  var ctx = setup({ copyOnAlt: false });
  var changes = 0;
  ctx.drake.on('effectchange', function () { changes++; });
  grab(ctx.a);
  movePointer(ctx.d, 10, 10);
  pressAlt();
  t.equal(changes, 0, 'no effectchange without the option');
  t.equal(order(ctx.A), 'b,c', 'original keeps moving out of the source');
  t.ok(ctx.B.contains(ctx.a), 'original is the preview node');
  t.notEqual(mirror().className.indexOf('gu-mirror'), -1, 'mirror keeps its base class');
  t.equal(mirror().className.indexOf('gu-mirror-copy'), -1, 'no copy hint with the option off');
  t.equal(mirror().className.indexOf('gu-mirror-move'), -1, 'no move hint with the option off');
  releaseMouse(ctx.d, 10, 10);
  t.equal(order(ctx.B), 'a,d,e', 'normal move drop lands in target');
  t.end();
});

test('alt toggles move to copy and back while the pointer never moves', function (t) {
  var ctx = setup();
  var effects = [];
  var shadows = [];
  var drops = 0;
  var cancels = 0;
  ctx.drake.on('effectchange', function (effect, node, source) {
    effects.push({ effect: effect, node: node, source: source });
  });
  ctx.drake.on('shadow', function (node) { shadows.push(node); });
  ctx.drake.on('drop', function () { drops++; });
  ctx.drake.on('cancel', function () { cancels++; });

  grab(ctx.a);
  movePointer(ctx.d, 10, 10); // move original into the target first
  t.ok(ctx.B.contains(ctx.a), 'original previews in target');
  t.equal(order(ctx.A), 'b,c', 'source lost the original while moving');

  pressAlt(); // pointer stays at 10,10
  t.equal(effects.length, 1, 'one effectchange on switch to copy');
  t.equal(effects[0].effect, 'copy', 'effect is copy');
  t.equal(effects[0].source, ctx.A, 'source is reported');
  t.notEqual(effects[0].node, ctx.a, 'a fresh clone previews the copy');
  var clone = effects[0].node;
  t.equal(order(ctx.A), 'a,b,c', 'original is back at its start slot in the source');
  t.ok(ctx.B.contains(clone), 'clone took over the target preview');
  t.notOk(ctx.B.contains(ctx.a), 'original no longer previews in target');
  t.notEqual(mirror().className.indexOf('gu-mirror-copy'), -1, 'mirror announces copy');
  t.equal(shadows[shadows.length - 1], clone, 'shadow event follows the clone');

  releaseAlt(); // still no pointer movement
  t.equal(effects.length, 2, 'one effectchange on switch back to move');
  t.equal(effects[1].effect, 'move', 'effect is move');
  t.equal(effects[1].node, ctx.a, 'the same original previews again');
  t.notOk(doc.body.contains(clone), 'the temporary clone is gone');
  t.ok(ctx.B.contains(ctx.a), 'original retook the target preview slot');
  t.notEqual(mirror().className.indexOf('gu-mirror-move'), -1, 'mirror announces move');
  t.equal(shadows[shadows.length - 1], ctx.a, 'shadow event follows the original');

  releaseMouse(ctx.d, 10, 10);
  t.equal(drops, 1, 'a single drop is emitted');
  t.equal(cancels, 0, 'no cancel is emitted');
  t.equal(order(ctx.B), 'a,d,e', 'target order is correct');
  t.equal(order(ctx.A), 'b,c', 'source order is correct');
  t.equal(ctx.host.querySelectorAll('.gu-mirror').length, 0, 'mirror is cleaned up');
  t.end();
});

test('repeated keydown while alt is held clones only once', function (t) {
  var ctx = setup();
  var changes = 0;
  ctx.drake.on('effectchange', function () { changes++; });
  grab(ctx.a);
  movePointer(ctx.d, 10, 10);
  pressAlt();
  pressAlt();
  pressAlt();
  pressAlt();
  t.equal(changes, 1, 'only the first keydown switches');
  t.equal(ctx.A.children.length, 3, 'source holds original plus two blocks');
  t.equal(ctx.B.children.length, 3, 'target holds one clone plus two blocks');
  t.equal(ctx.host.querySelectorAll('.gu-mirror').length, 1, 'a single mirror exists');
  releaseMouse(ctx.d, 10, 10, true);
  t.end();
});

test('grabbing while alt is already held starts as a copy and preserves the original', function (t) {
  var ctx = setup();
  var pings = 0;
  ctx.a.addEventListener('ping', function () { pings++; });
  var effects = [];
  var dropped = [];
  ctx.drake.on('effectchange', function (effect, node, source) {
    effects.push({ effect: effect, node: node, source: source });
  });
  ctx.drake.on('drop', function (item, target, source) {
    dropped.push({ item: item, target: target, source: source });
  });

  grab(ctx.a, true);
  movePointer(ctx.d, 10, 10, true);
  t.equal(effects.length, 1, 'alt held at grab time still switches to copy');
  t.equal(effects[0].effect, 'copy', 'effect is copy');
  var clone = effects[0].node;
  t.notEqual(clone, ctx.a, 'preview is a clone');
  t.ok(ctx.A.contains(ctx.a), 'original never left the source');
  t.ok(ctx.B.contains(clone), 'clone previews in target');

  events.raise(ctx.a, 'ping', {});
  t.equal(pings, 1, 'original still answers its own listener while copied');

  releaseMouse(ctx.d, 10, 10, true);
  t.equal(dropped.length, 1, 'one drop');
  t.equal(dropped[0].item, clone, 'drop item is the committed clone');
  t.equal(dropped[0].target, ctx.B, 'drop target is the target container');
  t.equal(dropped[0].source, ctx.A, 'drop source is the source container');
  t.ok(ctx.A.contains(ctx.a), 'original survives in the source');
  events.raise(ctx.a, 'ping', {});
  t.equal(pings, 2, 'original bindings survive the whole copy cycle');
  t.notOk(doc.body.contains(clone) === false && ctx.A.contains(ctx.a) === false, 'original node still exists');
  t.end();
});

test('window blur restores the original, discards the clone and leaves a clean next drag', function (t) {
  var ctx = setup();
  var cancels = 0;
  var dragends = 0;
  var drops = 0;
  ctx.drake.on('cancel', function () { cancels++; });
  ctx.drake.on('dragend', function () { dragends++; });
  ctx.drake.on('drop', function () { drops++; });

  grab(ctx.a);
  movePointer(ctx.d, 10, 10);
  pressAlt();
  var clone = ctx.host.querySelector('.gu-transit');
  t.notEqual(clone, ctx.a, 'a clone is previewing');
  events.raise(win, 'blur', {});
  t.equal(cancels, 1, 'blur cancels once');
  t.equal(dragends, 1, 'blur ends the drag once');
  t.ok(ctx.A.contains(ctx.a), 'original came home');
  t.notOk(doc.body.contains(clone), 'clone was removed');
  t.equal(ctx.drake.dragging, false, 'drake is no longer dragging');

  releaseAlt();
  releaseMouse(null, 10, 10);
  t.equal(drops, 0, 'stale keyup/mouseup emit no drop');
  t.equal(cancels, 1, 'stale events emit no cancel either');

  var secondDrag = 0;
  ctx.drake.on('drag', function () { secondDrag++; });
  grab(ctx.b);
  t.equal(secondDrag, 1, 'a fresh drag can start');
  movePointer(ctx.e, 10, 50);
  t.ok(ctx.B.contains(ctx.b), 'fresh drag previews the new item');
  releaseMouse(ctx.e, 10, 50);
  t.equal(drops, 1, 'second drag drops exactly once');
  t.equal(ctx.drake.dragging, false, 'drake settles after the second drag');
  t.end();
});

test('repeated toggling rebuilds the clone without leaking nodes or mirrors', function (t) {
  var ctx = setup();
  grab(ctx.a);
  movePointer(ctx.d, 10, 10);
  pressAlt();
  var firstClone = findClone(ctx.B, ctx.a);
  t.ok(firstClone, 'first clone exists');
  releaseAlt();
  t.notOk(doc.body.contains(firstClone), 'first clone removed on switch back to move');
  pressAlt();
  var secondClone = findClone(ctx.B, ctx.a);
  t.ok(secondClone, 'a second clone is created on the next copy');
  t.notEqual(secondClone, firstClone, 'each copy switch builds a fresh clone');
  t.equal(ctx.B.children.length, 3, 'target never holds more than one preview node');
  t.equal(ctx.A.children.length, 3, 'source holds the original plus its two blocks');
  t.equal(ctx.host.querySelectorAll('.gu-mirror').length, 1, 'exactly one mirror at all times');
  t.equal(ctx.host.querySelectorAll('.gu-transit').length, 1, 'exactly one transit node at all times');
  releaseAlt();
  t.notOk(doc.body.contains(secondClone), 'second clone removed on the final move switch');
  t.equal(ctx.host.querySelectorAll('.gu-transit').length, 1, 'only the original remains in transit');
  releaseMouse(ctx.d, 10, 10);
  t.equal(order(ctx.B), 'a,d,e', 'move drop lands the original in target');
  t.equal(order(ctx.A), 'b,c', 'source is left with its remaining blocks');
  t.end();
});

test('restoring the original appends at the end when its anchor sibling was deleted', function (t) {
  var ctx = setup();
  grab(ctx.a);
  movePointer(ctx.d, 10, 10);
  t.equal(order(ctx.A), 'b,c', 'original left the source while moving');
  // the UI deletes the original's next sibling and inserts a fresh block
  ctx.A.removeChild(ctx.b);
  var injected = block('injected');
  ctx.A.insertBefore(injected, ctx.c);
  t.equal(order(ctx.A), 'injected,c', 'source changed underneath the drag');
  pressAlt(); // switch to copy: original must come home without rebuilding the source
  t.equal(order(ctx.A), 'injected,c,a', 'original is appended after the UI-inserted block');
  t.equal(ctx.A.children[ctx.A.children.length - 1], ctx.a, 'original lands at the source end');
  t.ok(ctx.A.contains(injected), 'the freshly inserted block is preserved');
  ctx.drake.cancel(true);
  t.equal(order(ctx.A), 'injected,c,a', 'cancel keeps the UI changes and the restored original');
  t.end();
});

test('copySortSource=true commits an in-source clone and keeps the original', function (t) {
  var ctx = setup({ copySortSource: true });
  var dropped = [];
  ctx.drake.on('drop', function (item, target, source) {
    dropped.push({ item: item, target: target, source: source });
  });
  grab(ctx.a);
  movePointer(ctx.c, 10, 90); // hover the end of the source
  pressAlt();
  t.equal(order(ctx.A), 'a,b,a,c', 'clone previews at the pointer slot inside the source');
  t.equal(ctx.A.children[0], ctx.a, 'original is restored to its start position');
  var clone = findClone(ctx.A, ctx.a);
  t.ok(clone, 'a clone previews inside the source');
  t.equal(ctx.A.contains(clone), true, 'clone is a real child of the source');
  releaseMouse(ctx.c, 10, 90, true);
  t.equal(dropped.length, 1, 'one drop for the in-source copy');
  t.equal(dropped[0].target, ctx.A, 'drop target is the source container');
  t.equal(dropped[0].source, ctx.A, 'drop source is the source container');
  t.equal(dropped[0].item, clone, 'committed node is the previewed clone');
  t.ok(ctx.A.contains(ctx.a), 'original is not deleted');
  t.equal(ctx.A.children.length, 4, 'source now holds original plus clone');
  var texts = order(ctx.A);
  t.notEqual(texts.indexOf('a'), texts.lastIndexOf('a'), 'original and clone are two separate nodes');
  t.equal(ctx.A.children[0], ctx.a, 'original kept its restored start position');
  t.end();
});

test('copySortSource=false never commits an in-source clone', function (t) {
  var ctx = setup({ copySortSource: false });
  var drops = 0;
  var cancels = 0;
  ctx.drake.on('drop', function () { drops++; });
  ctx.drake.on('cancel', function () { cancels++; });
  grab(ctx.a);
  movePointer(ctx.c, 10, 90);
  pressAlt();
  t.equal(ctx.A.children.length, 3, 'clone is detached while hovering the source');
  releaseMouse(ctx.c, 10, 90, true);
  t.equal(drops, 0, 'no drop is emitted');
  t.equal(cancels, 1, 'the cancel path clears the clone');
  t.equal(order(ctx.A), 'a,b,c', 'only the original remains, at its start position');
  t.notOk(ctx.host.querySelector('.gu-transit'), 'no preview node is left behind');
  t.end();
});

test('cancel(true) while in dynamic copy mode restores the original', function (t) {
  var ctx = setup();
  var copyCancels = 0;
  ctx.drake.on('cancel', function (item, container, source) {
    copyCancels++;
    t.notEqual(item, ctx.a, 'copy cancel reports the clone, matching fixed-copy semantics');
    t.equal(container, ctx.A, 'container is the source');
    t.equal(source, ctx.A, 'source is the source');
  });
  grab(ctx.a);
  movePointer(ctx.d, 10, 10);
  pressAlt();
  var clone = ctx.B.querySelector('.block');
  ctx.drake.cancel(true);
  t.equal(copyCancels, 1, 'cancel emitted once');
  t.equal(order(ctx.A), 'a,b,c', 'original is restored at the start');
  t.notOk(doc.body.contains(clone), 'clone is gone');

  var move = setup();
  var moveCancels = 0;
  move.drake.on('cancel', function (item, container, source) {
    moveCancels++;
    t.equal(item, move.a, 'move cancel reports the original identity');
    t.equal(container, move.A, 'container is the source');
    t.equal(source, move.A, 'source is the source');
  });
  grab(move.a);
  movePointer(move.d, 10, 10);
  move.drake.cancel(true);
  t.equal(moveCancels, 1, 'move cancel emitted once');
  t.equal(order(move.A), 'a,b,c', 'move cancel restores the original at the start');
  t.end();
});

test('destroy during a dynamic drag restores the original and removes the clone', function (t) {
  var ctx = setup();
  var changes = 0;
  ctx.drake.on('effectchange', function () { changes++; });
  grab(ctx.a);
  movePointer(ctx.d, 10, 10);
  pressAlt();
  var clone = ctx.B.children[0];
  ctx.drake.destroy();
  t.ok(ctx.A.contains(ctx.a), 'original is restored after destroy');
  t.notOk(doc.body.contains(clone), 'clone is removed after destroy');
  t.equal(ctx.drake.dragging, false, 'drake stopped');
  pressAlt();
  t.equal(changes, 1, 'keyboard listeners were torn down with the drake');
  t.end();
});

test('remove() drops only the clone in copy mode and the original in move mode', function (t) {
  var copyCtx = setup();
  var copyCancels = 0;
  copyCtx.drake.on('cancel', function () { copyCancels++; });
  grab(copyCtx.a);
  movePointer(copyCtx.d, 10, 10);
  pressAlt();
  copyCtx.drake.remove();
  t.equal(copyCancels, 1, 'copy remove is reported as cancel');
  t.ok(copyCtx.A.contains(copyCtx.a), 'remove in copy mode keeps the original');
  t.equal(order(copyCtx.A), 'a,b,c', 'original sits at the start again');

  var moveCtx = setup();
  var removes = 0;
  moveCtx.drake.on('remove', function (item, container, source) {
    removes++;
    t.equal(item, moveCtx.a, 'remove reports the original');
    t.equal(source, moveCtx.A, 'source is reported');
  });
  grab(moveCtx.a);
  movePointer(moveCtx.d, 10, 10);
  moveCtx.drake.remove();
  t.equal(removes, 1, 'move remove is reported once');
  t.notOk(doc.body.contains(moveCtx.a), 'remove in move mode deletes the original');
  t.end();
});

test('manual drake.start begins as move and still toggles with alt', function (t) {
  var ctx = setup();
  var effects = [];
  ctx.drake.on('effectchange', function (effect, node) {
    effects.push({ effect: effect, node: node });
  });
  ctx.drake.start(ctx.a);
  t.equal(ctx.drake.dragging, true, 'manual start drags');
  t.equal(effects.length, 0, 'manual start begins in move mode');
  pressAlt();
  t.equal(effects.length, 1, 'alt switches the manual drag');
  t.equal(effects[0].effect, 'copy', 'manual drag can copy');
  t.notEqual(effects[0].node, ctx.a, 'clone previews the copy');
  t.ok(ctx.A.contains(ctx.a), 'original stayed in the source');
  releaseAlt();
  t.equal(effects[1].effect, 'move', 'alt release returns to move');
  t.equal(effects[1].node, ctx.a, 'original previews again');
  ctx.drake.cancel(true);
  t.equal(order(ctx.A), 'a,b,c', 'cancel restores the original');
  t.end();
});

test('fixed copy strategy keeps its legacy behavior with copyOnAlt enabled', function (t) {
  var ctx = setup({ copy: true, copyOnAlt: true });
  var changes = 0;
  var clones = [];
  ctx.drake.on('effectchange', function () { changes++; });
  ctx.drake.on('cloned', function (clone, original, type) {
    if (type === 'copy') { clones.push({ clone: clone, original: original }); }
  });
  grab(ctx.a);
  t.equal(clones.length, 1, 'fixed copy clones at drag start');
  t.equal(clones[0].original, ctx.a, 'cloned original is the grabbed item');
  movePointer(ctx.d, 10, 10);
  pressAlt();
  releaseAlt();
  t.equal(changes, 0, 'alt never flips a fixed copy drag');
  t.ok(ctx.A.contains(ctx.a), 'fixed copy leaves the original at home');
  var cancels = 0;
  ctx.drake.on('cancel', function () { cancels++; });
  ctx.drake.remove();
  t.equal(cancels, 1, 'fixed copy remove still emits cancel');
  t.ok(ctx.A.contains(ctx.a), 'fixed copy remove never touches the original');
  t.end();
});

test('touch grabs ignore copyOnAlt and keep the fixed move rules', function (t) {
  var ctx = setup();
  var changes = 0;
  ctx.drake.on('effectchange', function () { changes++; });
  events.raise(ctx.a, 'touchstart', { which: 1 });
  events.raise(root, 'touchmove', { which: 1, clientX: 10, clientY: 10 });
  t.equal(ctx.drake.dragging, true, 'touch drag started');
  pressAlt();
  t.equal(changes, 0, 'alt does not switch a touch drag');
  t.ok(ctx.A.contains(ctx.a), 'original remains the dragged node');
  t.equal(ctx.host.querySelector('.gu-transit'), ctx.a, 'original carries the transit class');
  ctx.drake.cancel(true);
  t.equal(order(ctx.A), 'a,b,c', 'touch cancel restores the original');
  t.end();
});

test('a keypress with no pointer movement re-runs accepts at the last coordinates', function (t) {
  var accepted = [];
  var ctx = setup({
    accepts: function (item, target) {
      accepted.push({ target: target, x: pointer.x, y: pointer.y });
      return target !== ctx.B;
    }
  });
  grab(ctx.a);
  movePointer(ctx.d, 10, 10);
  t.ok(accepted.length > 0, 'accepts ran while moving');
  accepted.length = 0;
  pressAlt(); // pointer does not move
  t.ok(accepted.length > 0, 'accepts is re-evaluated on the keypress');
  t.equal(accepted[0].x, 10, 're-evaluation uses the last pointer x');
  t.equal(accepted[0].y, 10, 're-evaluation uses the last pointer y');
  t.equal(pointer.el, ctx.d, 'pointer target was never changed by the keyboard');
  ctx.drake.cancel(true);
  t.end();
});

test('release settles on the final key state rather than a stale preview', function (t) {
  var ctx = setup();
  var dropped = [];
  ctx.drake.on('drop', function (item, target) { dropped.push({ item: item, target: target }); });
  grab(ctx.a);
  movePointer(ctx.d, 10, 10);
  pressAlt(); // copy preview currently sits in B
  var staleClone = findClone(ctx.B, ctx.a);
  releaseAlt(); // back to move, still no pointer movement
  releaseMouse(ctx.d, 10, 10);
  t.equal(dropped.length, 1, 'one drop');
  t.equal(dropped[0].item, ctx.a, 'drop commits the move original, not the stale clone');
  t.notOk(doc.body.contains(staleClone), 'stale clone does not survive');
  t.ok(ctx.B.contains(ctx.a), 'original is in the target');
  t.end();
});
