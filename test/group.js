'use strict';

var test = require('tape');
var events = require('./lib/events');
var dragula = require('..');

function box (el, x, y, w, h) {
  el.style.position = 'absolute';
  el.style.left = x + 'px';
  el.style.top = y + 'px';
  el.style.width = w + 'px';
  el.style.height = h + 'px';
  return el;
}

function card (text) {
  var el = document.createElement('div');
  el.className = 'card';
  el.textContent = text;
  box(el, 0, 0, 280, 30);
  return el;
}

function containers () {
  var a = box(document.createElement('div'), 0, 60, 300, 200);
  var b = box(document.createElement('div'), 0, 300, 300, 200);
  document.body.appendChild(a);
  document.body.appendChild(b);
  return [a, b];
}

function move (x, y, hit) {
  // the headless harness stubs elementFromPoint; browsers compute it for real
  if (typeof window !== 'undefined' && typeof window.__setHitElement === 'function') {
    window.__setHitElement(hit || document.body);
  }
  events.raise(document.documentElement, 'mousemove', { clientX: x, clientY: y });
}

test('group: drake exposes startGroup', function (t) {
  var drake = dragula();
  t.equal(typeof drake.startGroup, 'function', 'startGroup is a method');
  t.end();
});

test('group: startGroup refuses invalid selections without starting a drag', function (t) {
  var els = containers();
  var a = els[0];
  var c1 = card('c1');
  var placeholder = card('placeholder');
  placeholder.className = 'placeholder';
  a.appendChild(c1);
  a.appendChild(placeholder);
  var detached = card('detached');
  var drake = dragula(els, {
    moves: function (el) { return el.className.indexOf('placeholder') === -1; }
  });

  t.equal(drake.startGroup([]), false, 'empty selection is refused');
  t.equal(drake.startGroup([detached]), false, 'detached node is refused');
  t.equal(drake.startGroup([document.body]), false, 'non-card nodes are refused');
  t.equal(drake.startGroup([placeholder]), false, 'placeholder rejected by moves is refused');
  t.equal(drake.dragging, false, 'no drag started for bad selections');
  t.equal(drake.startGroup([c1, c1]), true, 'duplicate entries are de-duplicated and accepted');
  t.equal(drake.dragging, true, 'valid selection starts a group drag');
  t.equal(drake.startGroup([c1]), false, 'a second group cannot start while one is already dragging');
  drake.destroy();
  t.end();
});

test('group: start freezes sources and siblings, renders one mirror for the whole group', function (t) {
  var els = containers();
  var a = els[0];
  var c1 = card('c1');
  var c2 = card('c2');
  var c3 = card('c3');
  a.appendChild(c1);
  a.appendChild(c2);
  a.appendChild(c3);
  var drake = dragula(els);
  var drags = [];
  var groupDrags = [];
  drake.on('drag', function (el, source) { drags.push({ el: el, source: source }); });
  drake.on('group:drag', function (items, sources, details) {
    groupDrags.push({ items: items, sources: sources, details: details });
  });

  t.equal(drake.startGroup([c1, c2, c3]), true, 'group drag starts');
  t.equal(drags.length, 3, 'one drag event per card');
  t.deepEqual(drags.map(function (d) { return d.el; }), [c1, c2, c3], 'drag events keep group order');
  t.ok(drags.every(function (d) { return d.source === a; }), 'drag events report the origin container');
  t.equal(groupDrags.length, 1, 'one group:drag event');
  t.deepEqual(groupDrags[0].items, [c1, c2, c3], 'group:drag reports the selection in order');
  t.deepEqual(groupDrags[0].sources, [a, a, a], 'group:drag reports frozen sources');
  t.deepEqual(groupDrags[0].details.map(function (d) { return d.sibling; }), [c2, c3, null], 'original anchors are frozen');
  t.ok(groupDrags[0].details.every(function (d) { return d.alive === true; }), 'all cards start alive');
  t.ok([c1, c2, c3].every(function (c) { return c.className.indexOf('gu-transit') !== -1; }), 'every card gets gu-transit');

  var mirror = document.body.querySelector('.gu-group-mirror');
  t.ok(mirror, 'a group mirror is rendered');
  t.equal(mirror.querySelectorAll('.gu-group-card').length, 3, 'mirror shows one clone per card');
  t.notOk(mirror.contains(c1) || mirror.contains(c2) || mirror.contains(c3), 'mirror contains clones, never the original cards');
  t.notOk(mirror.contains(document.querySelector('.placeholder')), 'placeholders are not part of the mirror');
  drake.destroy();
  t.end();
});

test('group: mirror clones do not copy card event listeners', function (t) {
  var els = containers();
  var a = els[0];
  var c1 = card('c1');
  var clicks = 0;
  c1.addEventListener('click', function () { clicks++; });
  a.appendChild(c1);
  var drake = dragula(els);
  drake.startGroup([c1]);
  var clone = document.body.querySelector('.gu-group-mirror .gu-group-card');
  t.notEqual(clone, c1, 'mirror node is a clone');
  events.raise(clone, 'click');
  t.equal(clicks, 0, 'clicking the mirror clone does not invoke the card listener');
  events.raise(c1, 'click');
  t.equal(clicks, 1, 'the original card keeps its listener');
  drake.destroy();
  t.end();
});

test('group: drop moves every card in order and emits per-item plus group details', function (t) {
  var els = containers();
  var a = els[0];
  var b = els[1];
  var c1 = card('c1');
  var c2 = card('c2');
  var c3 = card('c3');
  a.appendChild(c1);
  a.appendChild(c2);
  a.appendChild(c3);
  var drops = [];
  var groupDrops = [];
  var drake = dragula(els);
  drake.on('drop', function (el, target, source, sibling) {
    drops.push({ el: el, target: target, source: source, sibling: sibling });
  });
  drake.on('group:drop', function (items, target, sources, details, references) {
    groupDrops.push({ items: items, target: target, sources: sources, details: details, references: references });
  });

  drake.startGroup([c1, c2, c3]);
  move(50, 400, b); // over container b
  t.equal(drake.dragging, true, 'still dragging while previewing');
  drake.end();

  t.deepEqual(Array.prototype.slice.call(b.children), [c1, c2, c3], 'all cards land in target in original order');
  t.equal(a.children.length, 0, 'source container is empty');
  t.equal(drops.length, 3, 'one drop event per card');
  t.deepEqual(drops.map(function (d) { return d.el; }), [c1, c2, c3], 'drop events keep group order');
  t.ok(drops.every(function (d) { return d.target === b && d.source === a; }), 'drop events carry target and source');
  t.equal(groupDrops.length, 1, 'one group:drop event');
  t.equal(groupDrops[0].target, b, 'group:drop reports the target container');
  t.deepEqual(groupDrops[0].items, [c1, c2, c3], 'group:drop reports every card');
  t.ok(groupDrops[0].details.every(function (d) { return d.alive === true && d.source === a; }), 'group:drop details are per-card');
  t.equal(drake.dragging, false, 'drag finished');
  t.end();
});

test('group: accepts must pass for every card or the target refuses the whole group', function (t) {
  var els = containers();
  var a = els[0];
  var b = els[1];
  var c1 = card('c1');
  var c2 = card('c2');
  a.appendChild(c1);
  a.appendChild(c2);
  var cancels = [];
  var spills = [];
  var groupCancels = [];
  var drake = dragula(els, {
    accepts: function (el, target) { return target !== b; }
  });
  drake.on('cancel', function (el, container, source) { cancels.push({ el: el, container: container, source: source }); });
  drake.on('group:cancel', function (items, sources, details, info) { groupCancels.push({ items: items, info: info }); });
  drake.on('group:spill', function (items, sources, details, info) { spills.push(info); });

  drake.startGroup([c1, c2]);
  move(50, 400, b); // b refuses the group
  t.deepEqual(Array.prototype.slice.call(a.children), [c1, c2], 'nothing is moved into a refusing target');
  drake.end();

  t.equal(spills.length, 1, 'spill is reported');
  t.equal(spills[0].action, 'cancel', 'spill defaults to a cancel action');
  t.equal(cancels.length, 2, 'one cancel event per card');
  t.equal(groupCancels.length, 1, 'one group:cancel event');
  t.equal(groupCancels[0].info.reverted, false, 'group:cancel reports no revert happened');
  t.deepEqual(Array.prototype.slice.call(a.children), [c1, c2], 'cards stay in their origin container');
  t.equal(drake.dragging, false, 'drag finished');
  t.end();
});

test('group: one card failing rejects the entire group, even if every other card passes', function (t) {
  var els = containers();
  var a = els[0];
  var b = els[1];
  var c1 = card('c1');
  var c2 = card('c2');
  c2.className += ' gd-blocked';
  a.appendChild(c1);
  a.appendChild(c2);
  var acceptedCalls = [];
  var drake = dragula(els, {
    accepts: function (el, target) {
      acceptedCalls.push(el);
      return !(target === b && el === c2); // only c2 is unwelcome in b
    }
  });

  drake.startGroup([c1, c2]);
  move(50, 400, b);
  t.deepEqual(Array.prototype.slice.call(a.children), [c1, c2], 'the whole group stays put when a single card is refused');
  t.equal(b.children.length, 0, 'nothing is inserted into the refusing container');
  drake.end();

  t.ok(acceptedCalls.indexOf(c1) !== -1, 'accepts was consulted for the welcome card');
  t.ok(acceptedCalls.indexOf(c2) !== -1, 'accepts was consulted for the blocked card');
  t.deepEqual(Array.prototype.slice.call(a.children), [c1, c2], 'group order in the origin is untouched');
  t.equal(drake.dragging, false, 'drag finished');
  t.end();
});

test('group: a target that starts accepting but rejects at drop time refuses the whole group atomically', function (t) {
  var els = containers();
  var a = els[0];
  var b = els[1];
  var c1 = card('c1');
  var c2 = card('c2');
  a.appendChild(c1);
  a.appendChild(c2);
  var rejections = [];
  var drops = [];
  var allowDrop = true;
  var drake = dragula(els, {
    revertOnSpill: true,
    accepts: function (el, target) { return target !== b || allowDrop; }
  });
  drake.on('group:drop:rejected', function (items, target) { rejections.push(target); });
  drake.on('group:drop', function () { drops.push(true); });

  drake.startGroup([c1, c2]);
  move(50, 400, b); // accepted during preview
  allowDrop = false; // app changes the rules while the group is in flight
  drake.end();

  t.equal(rejections.length, 1, 'group:drop:rejected fires once');
  t.equal(rejections[0], b, 'the rejecting container is reported');
  t.equal(drops.length, 0, 'no group:drop is emitted for a rejected drop');
  t.deepEqual(Array.prototype.slice.call(a.children), [c1, c2], 'both cards remain in their origin, nothing was half-dropped');
  t.equal(b.children.length, 0, 'the target never receives the group');
  t.equal(drake.dragging, false, 'the drag still ends cleanly');
  t.end();
});

test('group: over, out and shadow events track the previewed container per card', function (t) {
  var els = containers();
  var a = els[0];
  var b = els[1];
  var c1 = card('c1');
  var c2 = card('c2');
  a.appendChild(c1);
  a.appendChild(c2);
  var overs = [];
  var outs = [];
  var shadows = [];
  var groupOvers = [];
  var drake = dragula(els);
  drake.on('over', function (el, container) { overs.push({ el: el, container: container }); });
  drake.on('out', function (el, container) { outs.push({ el: el, container: container }); });
  drake.on('shadow', function (el) { shadows.push(el); });
  drake.on('group:over', function (items, container) { groupOvers.push(container); });

  drake.startGroup([c1, c2]);
  move(50, 400, b);
  t.deepEqual(groupOvers, [b], 'one group:over for the entered container');
  t.equal(overs.length, 2, 'one per-card over event');
  t.ok(shadows.indexOf(c1) !== -1 && shadows.indexOf(c2) !== -1, 'a shadow event fires per card');
  move(50, 100, a); // back over the origin
  t.equal(outs.filter(function (o) { return o.container === b; }).length, 2, 'leaving b emits one out per card');
  drake.end();
  t.equal(drake.dragging, false, 'drag finished');
  t.end();
});

test('group: spill with revertOnSpill reports the revert action and restores order', function (t) {
  var els = containers();
  var a = els[0];
  var b = els[1];
  var c1 = card('c1');
  var c2 = card('c2');
  var keeper = card('keeper');
  a.appendChild(c1);
  a.appendChild(c2);
  a.appendChild(keeper);
  var spills = [];
  var drake = dragula(els, { revertOnSpill: true });
  drake.on('group:spill', function (items, sources, details, info) { spills.push(info); });

  drake.startGroup([c1, c2]);
  move(50, 400, b); // preview into b
  if (typeof window !== 'undefined' && typeof window.__setHitElement === 'function') {
    window.__setHitElement(document.body); // pointer now over no container
  }
  events.raise(document.documentElement, 'mousemove', { clientX: 50, clientY: 100 });
  drake.end(); // spilled, revertOnSpill must roll the group back

  t.equal(spills.length, 1, 'one spill event');
  t.equal(spills[0].action, 'revert', 'spill action is revert');
  t.deepEqual(Array.prototype.slice.call(a.children), [c1, c2, keeper], 'group is restored in original order');
  t.equal(b.children.length, 0, 'previewed target is emptied');
  t.equal(drake.dragging, false, 'drag finished');
  t.end();
});

test('group: cancel(true) restores cards through surviving anchors in original order', function (t) {
  var els = containers();
  var a = els[0];
  var b = els[1];
  var c1 = card('c1');
  var c2 = card('c2');
  var c3 = card('c3');
  var keeper = card('keeper');
  a.appendChild(c1);
  a.appendChild(c2);
  a.appendChild(c3);
  a.appendChild(keeper);
  var drake = dragula(els, { revertOnSpill: true });

  drake.startGroup([c1, c2, c3]);
  move(50, 400, b); // preview into b
  t.deepEqual(Array.prototype.slice.call(b.children), [c1, c2, c3], 'preview moves the group');
  drake.cancel(true);

  t.deepEqual(Array.prototype.slice.call(a.children), [c1, c2, c3, keeper], 'cards are restored around surviving anchors');
  t.equal(b.children.length, 0, 'target is emptied on revert');
  t.equal(drake.dragging, false, 'drag finished');
  t.end();
});

test('group: lost anchors fall back to the origin container tail', function (t) {
  var els = containers();
  var a = els[0];
  var b = els[1];
  var c1 = card('c1');
  var c2 = card('c2');
  var anchor1 = card('anchor1');
  var anchor2 = card('anchor2');
  a.appendChild(c1);
  a.appendChild(anchor1);
  a.appendChild(c2);
  a.appendChild(anchor2);
  var drake = dragula(els, { revertOnSpill: true });

  drake.startGroup([c1, c2]);
  move(50, 400, b);
  a.removeChild(anchor1); // app destroys an anchor mid-drag
  a.removeChild(anchor2);
  drake.cancel(true);

  t.deepEqual(Array.prototype.slice.call(a.children), [c1, c2], 'cards go back to origin tail when every anchor is gone');
  t.equal(drake.dragging, false, 'drag finished');
  t.end();
});

test('group: destroyed source container uses revertContainer, and rejects atomically until valid', function (t) {
  var els = containers();
  var a = els[0];
  var b = els[1];
  var recovery = box(document.createElement('div'), 320, 60, 300, 200);
  document.body.appendChild(recovery);
  var c1 = card('c1');
  var c2 = card('c2');
  a.appendChild(c1);
  a.appendChild(c2);
  var allowRecovery = false;
  var rejected = [];
  var drake = dragula(els, {
    revertOnSpill: true,
    revertContainer: function () { return allowRecovery ? recovery : null; }
  });
  drake.on('group:cancel:rejected', function (items, sources, details, info) {
    rejected.push({ items: items, info: info });
  });

  drake.startGroup([c1, c2]);
  move(50, 400, b);
  document.body.removeChild(a); // app destroys the origin container
  t.equal(drake.cancel(true), void 0, 'cancel with no recovery returns void and keeps dragging');
  t.equal(rejected.length, 1, 'group:cancel:rejected is emitted');
  t.equal(rejected[0].info.reason, 'unrecoverable-container', 'rejection reason is reported');
  t.equal(drake.dragging, true, 'drag stays alive after a rejected restore plan');
  t.deepEqual(Array.prototype.slice.call(b.children), [c1, c2], 'no card is moved by the failed plan');

  allowRecovery = true;
  drake.cancel(true);
  t.deepEqual(Array.prototype.slice.call(recovery.children), [c1, c2], 'whole group is restored through revertContainer');
  t.equal(drake.dragging, false, 'drag finished after successful recovery');
  t.end();
});

test('group: one invalid recovery target rejects the plan for the entire group', function (t) {
  var els = containers();
  var a = els[0];
  var b = els[1];
  var recovery = box(document.createElement('div'), 320, 60, 300, 200);
  document.body.appendChild(recovery);
  var c1 = card('c1');
  var c2 = card('c2');
  a.appendChild(c1);
  b.appendChild(c2);
  var allowRecovery = false;
  var drake = dragula(els, {
    revertOnSpill: true,
    revertContainer: function (item) {
      if (item === c2) { return allowRecovery ? recovery : null; }
      return a;
    }
  });

  drake.startGroup([c1, c2]);
  document.body.removeChild(b); // c2's origin is destroyed with no recovery yet
  drake.cancel(true);
  t.equal(drake.dragging, true, 'group drag stays alive');
  t.ok(a.contains(c1), 'the recoverable card is not moved half-way');
  t.notOk(recovery.contains(c1) || recovery.contains(c2), 'nothing is restored before the whole plan is valid');

  allowRecovery = true;
  drake.cancel(true);
  t.ok(a.contains(c1), 'first card goes back to its own origin');
  t.deepEqual(Array.prototype.slice.call(recovery.children), [c2], 'second card uses the recovery container');
  t.equal(drake.dragging, false, 'drag finished');
  t.end();
});

test('group: app inserts other cards during the drag without breaking the drop', function (t) {
  var els = containers();
  var a = els[0];
  var b = els[1];
  var c1 = card('c1');
  var c2 = card('c2');
  var intruder = card('intruder');
  a.appendChild(c1);
  a.appendChild(c2);
  var drake = dragula(els);

  drake.startGroup([c1, c2]);
  move(50, 400, b);
  b.appendChild(intruder); // app inserts a foreign card while dragging
  drake.end();

  t.deepEqual(Array.prototype.slice.call(b.children).filter(function (el) { return el !== intruder; }), [c1, c2], 'group order is preserved next to the inserted card');
  t.equal(drake.dragging, false, 'drag finished');
  t.end();
});

test('group: app removes a group card mid-drag and drop details flag it as not alive', function (t) {
  var els = containers();
  var a = els[0];
  var b = els[1];
  var c1 = card('c1');
  var c2 = card('c2');
  var c3 = card('c3');
  a.appendChild(c1);
  a.appendChild(c2);
  a.appendChild(c3);
  var groupDrops = [];
  var drake = dragula(els);
  drake.on('group:drop', function (items, target, sources, details) {
    groupDrops.push({ items: items, details: details });
  });

  drake.startGroup([c1, c2, c3]);
  move(50, 400, b);
  b.removeChild(c2); // app removes one of the dragged cards from the DOM
  drake.end();

  t.deepEqual(Array.prototype.slice.call(b.children), [c1, c3], 'only surviving cards are dropped, in order');
  t.notOk(document.contains(c2), 'removed card stays removed');
  t.deepEqual(groupDrops[0].details.map(function (d) { return d.alive; }), [true, false, true], 'per-card details report liveness');
  t.equal(drake.dragging, false, 'drag finished');
  t.end();
});

test('group: copy mode clones every card and leaves originals in place', function (t) {
  var els = containers();
  var a = els[0];
  var b = els[1];
  var c1 = card('c1');
  var c2 = card('c2');
  a.appendChild(c1);
  a.appendChild(c2);
  var drops = [];
  var cloned = [];
  var drake = dragula(els, { copy: true });
  drake.on('drop', function (el) { drops.push(el); });
  drake.on('cloned', function (clone, original, type) { cloned.push({ clone: clone, original: original, type: type }); });

  drake.startGroup([c1, c2]);
  move(50, 400, b);
  drake.end();

  t.deepEqual(Array.prototype.slice.call(a.children), [c1, c2], 'originals never leave the source container');
  t.equal(b.children.length, 2, 'two clones land in the target');
  t.ok(drops.every(function (el) { return el !== c1 && el !== c2; }), 'drop events carry the copies');
  t.equal(cloned.filter(function (c) { return c.type === 'copy'; }).length, 2, 'one copy clone per card');
  t.ok(cloned.some(function (c) { return c.type === 'mirror'; }), 'mirror clones are announced too');
  t.equal(drake.dragging, false, 'drag finished');
  t.end();
});

test('group: removeOnSpill removes the whole group with per-item events', function (t) {
  var els = containers();
  var a = els[0];
  var c1 = card('c1');
  var c2 = card('c2');
  a.appendChild(c1);
  a.appendChild(c2);
  var removes = [];
  var groupRemoves = [];
  var drake = dragula(els, { removeOnSpill: true });
  drake.on('remove', function (el, container, source) { removes.push({ el: el, container: container, source: source }); });
  drake.on('group:remove', function (items, containersList, sources, details) {
    groupRemoves.push({ items: items, containers: containersList, details: details });
  });

  drake.startGroup([c1, c2]);
  drake.end(); // spilled, no target ever hovered

  t.equal(a.children.length, 0, 'every card is removed');
  t.deepEqual(removes.map(function (r) { return r.el; }), [c1, c2], 'one remove event per card');
  t.ok(removes.every(function (r) { return r.container === a && r.source === a; }), 'remove events carry container and source');
  t.equal(groupRemoves.length, 1, 'one group:remove event');
  t.deepEqual(groupRemoves[0].items, [c1, c2], 'group:remove lists every card');
  t.equal(drake.dragging, false, 'drag finished');
  t.end();
});

test('group: destroy ends a group drag and tears the mirror down', function (t) {
  var els = containers();
  var a = els[0];
  var c1 = card('c1');
  var c2 = card('c2');
  a.appendChild(c1);
  a.appendChild(c2);
  var dragEnds = [];
  var groupEnds = [];
  var drake = dragula(els, { revertOnSpill: true });
  drake.on('dragend', function (el) { dragEnds.push(el); });
  drake.on('group:dragend', function (items) { groupEnds.push(items); });

  drake.startGroup([c1, c2]);
  drake.destroy();

  t.equal(drake.dragging, false, 'drake stops dragging');
  t.notOk(document.querySelector('.gu-group-mirror'), 'group mirror is removed');
  t.deepEqual(dragEnds, [c1, c2], 'dragend fires once per card');
  t.equal(groupEnds.length, 1, 'group:dragend fires once');
  t.deepEqual(Array.prototype.slice.call(a.children), [c1, c2], 'cards remain in their origin');
  t.end();
});

test('group: calling cancel() again from inside an event callback does not run the teardown twice', function (t) {
  var els = containers();
  var a = els[0];
  var c1 = card('c1');
  var c2 = card('c2');
  a.appendChild(c1);
  a.appendChild(c2);
  var cancels = 0;
  var groupCancels = 0;
  var dragEnds = 0;
  var drake = dragula(els, { revertOnSpill: true });
  drake.on('group:spill', function () { drake.cancel(true); });
  drake.on('cancel', function () { cancels++; });
  drake.on('group:cancel', function () { groupCancels++; });
  drake.on('group:dragend', function () { dragEnds++; });

  drake.startGroup([c1, c2]);
  t.doesNotThrow(function () { drake.end(); }, 're-entrant cancel does not throw');
  t.equal(cancels, 2, 'per-card cancel fires exactly once per card');
  t.equal(groupCancels, 1, 'group:cancel fires once');
  t.equal(dragEnds, 1, 'group:dragend fires once');
  t.equal(drake.dragging, false, 'drag finished');
  t.end();
});

test('group: cards selected from different containers keep per-card sources in events', function (t) {
  var els = containers();
  var a = els[0];
  var b = els[1];
  var c = box(document.createElement('div'), 320, 300, 300, 200);
  document.body.appendChild(c);
  var c1 = card('c1');
  var c2 = card('c2');
  a.appendChild(c1);
  b.appendChild(c2);
  var drops = [];
  var drake = dragula([a, b, c]);
  drake.on('drop', function (el, target, source) { drops.push({ el: el, target: target, source: source }); });

  drake.startGroup([c1, c2]);
  if (typeof window !== 'undefined' && typeof window.__setHitElement === 'function') {
    window.__setHitElement(c);
  }
  events.raise(document.documentElement, 'mousemove', { clientX: 400, clientY: 400 });
  drake.end();

  t.deepEqual(Array.prototype.slice.call(c.children), [c1, c2], 'cards from different origins land together in order');
  t.deepEqual(drops.map(function (d) { return d.source; }), [a, b], 'each drop event keeps its own source');
  t.equal(drake.dragging, false, 'drag finished');
  t.end();
});
