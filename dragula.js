'use strict';

var emitter = require('contra/emitter');
var crossvent = require('crossvent');
var classes = require('./classes');
var doc = document;
var documentElement = doc.documentElement;

function dragula (initialContainers, options) {
  var len = arguments.length;
  if (len === 1 && Array.isArray(initialContainers) === false) {
    options = initialContainers;
    initialContainers = [];
  }
  var _mirror; // mirror image
  var _source; // source container
  var _item; // item being dragged
  var _offsetX; // reference x
  var _offsetY; // reference y
  var _moveX; // reference move x
  var _moveY; // reference move y
  var _initialSibling; // reference sibling when grabbed
  var _currentSibling; // reference sibling now
  var _copy; // item used for copying
  var _renderTimer; // timer for setTimeout renderMirrorImage
  var _lastDropTarget = null; // last container item was over
  var _grabbed; // holds mousedown context until first mousemove
  var _group; // group drag state, or null while dragging a single item

  var o = options || {};
  if (o.moves === void 0) { o.moves = always; }
  if (o.accepts === void 0) { o.accepts = always; }
  if (o.invalid === void 0) { o.invalid = invalidTarget; }
  if (o.containers === void 0) { o.containers = initialContainers || []; }
  if (o.isContainer === void 0) { o.isContainer = never; }
  if (o.copy === void 0) { o.copy = false; }
  if (o.copySortSource === void 0) { o.copySortSource = false; }
  if (o.revertOnSpill === void 0) { o.revertOnSpill = false; }
  if (o.removeOnSpill === void 0) { o.removeOnSpill = false; }
  if (o.direction === void 0) { o.direction = 'vertical'; }
  if (o.ignoreInputTextSelection === void 0) { o.ignoreInputTextSelection = true; }
  if (o.mirrorContainer === void 0) { o.mirrorContainer = doc.body; }
  if (o.revertContainer === void 0) { o.revertContainer = null; }

  var drake = emitter({
    containers: o.containers,
    start: manualStart,
    startGroup: manualStartGroup,
    end: end,
    cancel: cancel,
    remove: remove,
    destroy: destroy,
    canMove: canMove,
    dragging: false
  });

  if (o.removeOnSpill === true) {
    drake.on('over', spillOver).on('out', spillOut);
  }

  events();

  return drake;

  function isContainer (el) {
    return drake.containers.indexOf(el) !== -1 || o.isContainer(el);
  }

  function isGroupMode () {
    return !!_group;
  }

  function events (remove) {
    var op = remove ? 'remove' : 'add';
    touchy(documentElement, op, 'mousedown', grab);
    touchy(documentElement, op, 'mouseup', release);
  }

  function eventualMovements (remove) {
    var op = remove ? 'remove' : 'add';
    touchy(documentElement, op, 'mousemove', startBecauseMouseMoved);
  }

  function movements (remove) {
    var op = remove ? 'remove' : 'add';
    crossvent[op](documentElement, 'selectstart', preventGrabbed); // IE8
    crossvent[op](documentElement, 'click', preventGrabbed);
  }

  function destroy () {
    events(true);
    release({});
  }

  function preventGrabbed (e) {
    if (_grabbed) {
      e.preventDefault();
    }
  }

  function grab (e) {
    _moveX = e.clientX;
    _moveY = e.clientY;

    var ignore = whichMouseButton(e) !== 1 || e.metaKey || e.ctrlKey;
    if (ignore) {
      return; // we only care about honest-to-god left clicks and touch events
    }
    var item = e.target;
    var context = canStart(item);
    if (!context) {
      return;
    }
    _grabbed = context;
    eventualMovements();
    if (e.type === 'mousedown') {
      if (isInput(item)) { // see also: https://github.com/bevacqua/dragula/issues/208
        item.focus(); // fixes https://github.com/bevacqua/dragula/issues/176
      } else {
        e.preventDefault(); // fixes https://github.com/bevacqua/dragula/issues/155
      }
    }
  }

  function startBecauseMouseMoved (e) {
    if (!_grabbed) {
      return;
    }
    if (whichMouseButton(e) === 0) {
      release({});
      return; // when text is selected on an input and then dragged, mouseup doesn't fire. this is our only hope
    }

    // truthy check fixes #239, equality fixes #207, fixes #501
    if ((e.clientX !== void 0 && Math.abs(e.clientX - _moveX) <= (o.slideFactorX || 0)) &&
      (e.clientY !== void 0 && Math.abs(e.clientY - _moveY) <= (o.slideFactorY || 0))) {
      return;
    }

    if (o.ignoreInputTextSelection) {
      var clientX = getCoord('clientX', e) || 0;
      var clientY = getCoord('clientY', e) || 0;
      var elementBehindCursor = doc.elementFromPoint(clientX, clientY);
      if (isInput(elementBehindCursor)) {
        return;
      }
    }

    var grabbed = _grabbed; // call to end() unsets _grabbed
    eventualMovements(true);
    movements();
    end();
    start(grabbed);

    var offset = getOffset(_item);
    _offsetX = getCoord('pageX', e) - offset.left;
    _offsetY = getCoord('pageY', e) - offset.top;

    classes.add(_copy || _item, 'gu-transit');
    renderMirrorImage();
    drag(e);
  }

  function canStart (item) {
    if (drake.dragging && (_mirror || isGroupMode())) {
      return;
    }
    if (isContainer(item)) {
      return; // don't drag container itself
    }
    var handle = item;
    while (getParent(item) && isContainer(getParent(item)) === false) {
      if (o.invalid(item, handle)) {
        return;
      }
      item = getParent(item); // drag target should be a top element
      if (!item) {
        return;
      }
    }
    var source = getParent(item);
    if (!source) {
      return;
    }
    if (o.invalid(item, handle)) {
      return;
    }

    var movable = o.moves(item, source, handle, nextEl(item));
    if (!movable) {
      return;
    }

    return {
      item: item,
      source: source
    };
  }

  function canMove (item) {
    return !!canStart(item);
  }

  function manualStart (item) {
    var context = canStart(item);
    if (context) {
      start(context);
    }
  }

  function start (context) {
    if (isCopy(context.item, context.source)) {
      _copy = context.item.cloneNode(true);
      drake.emit('cloned', _copy, context.item, 'copy');
    }

    _source = context.source;
    _item = context.item;
    _initialSibling = _currentSibling = nextEl(context.item);

    drake.dragging = true;
    drake.emit('drag', _item, _source);
  }

  function invalidTarget () {
    return false;
  }

  function end () {
    if (!drake.dragging) {
      return;
    }
    if (isGroupMode()) {
      endGroup();
      return;
    }
    var item = _copy || _item;
    drop(item, getParent(item));
  }

  function ungrab () {
    _grabbed = false;
    eventualMovements(true);
    movements(true);
  }

  function release (e) {
    ungrab();

    if (!drake.dragging) {
      return;
    }
    if (isGroupMode()) {
      releaseGroup(e);
      return;
    }
    var item = _copy || _item;
    var clientX = getCoord('clientX', e) || 0;
    var clientY = getCoord('clientY', e) || 0;
    var elementBehindCursor = getElementBehindPoint(_mirror, clientX, clientY);
    var dropTarget = findDropTarget(elementBehindCursor, clientX, clientY);
    if (dropTarget && ((_copy && o.copySortSource) || (!_copy || dropTarget !== _source))) {
      drop(item, dropTarget);
    } else if (o.removeOnSpill) {
      remove();
    } else {
      cancel();
    }
  }

  function drop (item, target) {
    var parent = getParent(item);
    if (_copy && o.copySortSource && target === _source) {
      parent.removeChild(_item);
    }
    if (isInitialPlacement(target)) {
      drake.emit('cancel', item, _source, _source);
    } else {
      drake.emit('drop', item, target, _source, _currentSibling);
    }
    cleanup();
  }

  function remove () {
    if (!drake.dragging) {
      return;
    }
    if (isGroupMode()) {
      groupRemove();
      return;
    }
    var item = _copy || _item;
    var parent = getParent(item);
    if (parent) {
      parent.removeChild(item);
    }
    drake.emit(_copy ? 'cancel' : 'remove', item, parent, _source);
    cleanup();
  }

  function cancel (revert) {
    if (!drake.dragging) {
      return;
    }
    if (isGroupMode()) {
      var reverts = arguments.length > 0 ? revert : o.revertOnSpill;
      groupCancel(!!reverts);
      return;
    }
    var revertsSingle = arguments.length > 0 ? revert : o.revertOnSpill;
    var item = _copy || _item;
    var parent = getParent(item);
    var initial = isInitialPlacement(parent);
    if (initial === false && revertsSingle) {
      if (_copy) {
        if (parent) {
          parent.removeChild(_copy);
        }
      } else {
        _source.insertBefore(item, _initialSibling);
      }
    }
    if (initial || revertsSingle) {
      drake.emit('cancel', item, _source, _source);
    } else {
      drake.emit('drop', item, parent, _source, _currentSibling);
    }
    cleanup();
  }

  function cleanup () {
    var item = _copy || _item;
    ungrab();
    removeMirrorImage();
    if (item) {
      classes.rm(item, 'gu-transit');
    }
    if (_renderTimer) {
      clearTimeout(_renderTimer);
    }
    drake.dragging = false;
    if (_lastDropTarget) {
      drake.emit('out', item, _lastDropTarget, _source);
    }
    drake.emit('dragend', item);
    _source = _item = _copy = _initialSibling = _currentSibling = _renderTimer = _lastDropTarget = null;
  }

  function isInitialPlacement (target, s) {
    var sibling;
    if (s !== void 0) {
      sibling = s;
    } else if (_mirror) {
      sibling = _currentSibling;
    } else {
      sibling = nextEl(_copy || _item);
    }
    return target === _source && sibling === _initialSibling;
  }

  function findDropTarget (elementBehindCursor, clientX, clientY) {
    var target = elementBehindCursor;
    while (target && !accepted()) {
      target = getParent(target);
    }
    return target;

    function accepted () {
      var droppable = isContainer(target);
      if (droppable === false) {
        return false;
      }

      var immediate = getImmediateChild(target, elementBehindCursor);
      var reference = getReference(target, immediate, clientX, clientY);
      var initial = isInitialPlacement(target, reference);
      if (initial) {
        return true; // should always be able to drop it right back where it was
      }
      return o.accepts(_item, target, _source, reference);
    }
  }

  function drag (e) {
    if (!_mirror) {
      return;
    }
    e.preventDefault();

    var clientX = getCoord('clientX', e) || 0;
    var clientY = getCoord('clientY', e) || 0;
    var x = clientX - _offsetX;
    var y = clientY - _offsetY;

    _mirror.style.left = x + 'px';
    _mirror.style.top = y + 'px';

    var item = _copy || _item;
    var elementBehindCursor = getElementBehindPoint(_mirror, clientX, clientY);
    var dropTarget = findDropTarget(elementBehindCursor, clientX, clientY);
    var changed = dropTarget !== null && dropTarget !== _lastDropTarget;
    if (changed || dropTarget === null) {
      out();
      _lastDropTarget = dropTarget;
      over();
    }
    var parent = getParent(item);
    if (dropTarget === _source && _copy && !o.copySortSource) {
      if (parent) {
        parent.removeChild(item);
      }
      return;
    }
    var reference;
    var immediate = getImmediateChild(dropTarget, elementBehindCursor);
    if (immediate !== null) {
      reference = getReference(dropTarget, immediate, clientX, clientY);
    } else if (o.revertOnSpill === true && !_copy) {
      reference = _initialSibling;
      dropTarget = _source;
    } else {
      if (_copy && parent) {
        parent.removeChild(item);
      }
      return;
    }
    if (
      (reference === null && changed) ||
      reference !== item &&
      reference !== nextEl(item)
    ) {
      _currentSibling = reference;
      dropTarget.insertBefore(item, reference);
      drake.emit('shadow', item, dropTarget, _source);
    }
    function moved (type) { drake.emit(type, item, _lastDropTarget, _source); }
    function over () { if (changed) { moved('over'); } }
    function out () { if (_lastDropTarget) { moved('out'); } }
  }

  function spillOver (el) {
    classes.rm(el, 'gu-hide');
  }

  function spillOut (el) {
    if (drake.dragging) { classes.add(el, 'gu-hide'); }
  }

  function renderMirrorImage () {
    if (_mirror) {
      return;
    }
    var rect = _item.getBoundingClientRect();
    _mirror = _item.cloneNode(true);
    _mirror.style.width = getRectWidth(rect) + 'px';
    _mirror.style.height = getRectHeight(rect) + 'px';
    classes.rm(_mirror, 'gu-transit');
    classes.add(_mirror, 'gu-mirror');
    o.mirrorContainer.appendChild(_mirror);
    touchy(documentElement, 'add', 'mousemove', drag);
    classes.add(o.mirrorContainer, 'gu-unselectable');
    drake.emit('cloned', _mirror, _item, 'mirror');
  }

  function removeMirrorImage () {
    if (_mirror) {
      classes.rm(o.mirrorContainer, 'gu-unselectable');
      touchy(documentElement, 'remove', 'mousemove', drag);
      getParent(_mirror).removeChild(_mirror);
      _mirror = null;
    }
  }

  function getImmediateChild (dropTarget, target) {
    var immediate = target;
    while (immediate && immediate !== dropTarget && getParent(immediate) !== dropTarget) {
      immediate = getParent(immediate);
    }
    if (!immediate || immediate === documentElement) {
      return null;
    }
    return immediate;
  }

  function getReference (dropTarget, target, x, y) {
    var horizontal = o.direction === 'horizontal';
    var reference = target !== dropTarget ? inside() : outside();
    return reference;

    function outside () { // slower, but able to figure out any position
      var len = dropTarget.children.length;
      var i;
      var el;
      var rect;
      for (i = 0; i < len; i++) {
        el = dropTarget.children[i];
        rect = el.getBoundingClientRect();
        if (horizontal && (rect.left + rect.width / 2) > x) { return el; }
        if (!horizontal && (rect.top + rect.height / 2) > y) { return el; }
      }
      return null;
    }

    function inside () { // faster, but only available if dropped inside a child element
      var rect = target.getBoundingClientRect();
      if (horizontal) {
        return resolve(x > rect.left + getRectWidth(rect) / 2);
      }
      return resolve(y > rect.top + getRectHeight(rect) / 2);
    }

    function resolve (after) {
      return after ? nextEl(target) : target;
    }
  }

  function isCopy (item, container) {
    return typeof o.copy === 'boolean' ? o.copy : o.copy(item, container);
  }

  // ---------------------------------------------------------------------------
  // group drag
  //
  // A group drag is started through `drake.startGroup(items, event)`. The
  // caller owns the selection; every candidate is still validated through the
  // same `invalid` / `moves` / container checks as a solo drag, so placeholder
  // elements can never be treated as cards. At start time each card, its
  // origin container and its original next sibling are frozen, and a single
  // mirror renders the whole stack (clones are display-only: listeners are
  // never copied). A target only accepts the group when `accepts` passes for
  // every card, and the original group order is preserved for every move.
  // ---------------------------------------------------------------------------

  function manualStartGroup (items, event) {
    return startGroup(items, event);
  }

  function normalizeGroupItems (items) {
    if (!items) {
      return null;
    }
    if (items.nodeType === 1) {
      return [items];
    }
    if (Array.isArray(items)) {
      return items.slice();
    }
    if (typeof items.length === 'number') {
      return Array.prototype.slice.call(items);
    }
    return null;
  }

  function uniqueElements (list) {
    var out = [];
    list.forEach(function (el) {
      if (out.indexOf(el) === -1) {
        out.push(el);
      }
    });
    return out;
  }

  function startGroup (items, event) {
    if (drake.dragging) {
      return false;
    }
    var list = normalizeGroupItems(items);
    if (!list || !list.length) {
      return false;
    }
    var i;
    for (i = 0; i < list.length; i++) {
      var candidate = list[i];
      if (!candidate || candidate.nodeType !== 1 || isContainer(candidate)) {
        return false;
      }
      var candidateSource = getParent(candidate);
      if (!candidateSource || !isContainer(candidateSource)) {
        return false; // mirrors, placeholders and detached nodes are not cards
      }
      if (o.invalid(candidate, candidate) || !o.moves(candidate, candidateSource, candidate, nextEl(candidate))) {
        return false;
      }
    }
    list = uniqueElements(list);

    var g = {
      items: list,
      sources: [],
      siblings: [],
      copies: [],
      mirror: null,
      plan: null,
      lastDropTarget: null,
      lastAnchor: null,
      offsetX: 0,
      offsetY: 0,
      committed: false
    };

    // freeze the original placement of every card before anything moves
    list.forEach(function (item, index) {
      g.sources[index] = getParent(item);
      g.siblings[index] = nextEl(item);
      if (isCopy(item, g.sources[index])) {
        var clone = item.cloneNode(true);
        g.copies[index] = clone;
        drake.emit('cloned', clone, item, 'copy');
      }
      classes.add(item, 'gu-transit');
    });

    var primaryRect = list[0].getBoundingClientRect();
    var clientX = event ? getCoord('clientX', event) : void 0;
    var clientY = event ? getCoord('clientY', event) : void 0;
    g.offsetX = clientX === void 0 ? 0 : clientX - primaryRect.left;
    g.offsetY = clientY === void 0 ? 0 : clientY - primaryRect.top;

    _group = g;
    _item = list[0];
    _source = g.sources[0];
    drake.dragging = true;

    list.forEach(function (item, index) {
      drake.emit('drag', item, g.sources[index]);
    });
    drake.emit('group:drag', list.slice(), g.sources.slice(), groupDetails());

    renderGroupMirror();
    return true;
  }

  function groupMoved (index) {
    var g = _group;
    return g.copies[index] || g.items[index];
  }

  // copies are always managed by the drag; non-copies are only live while the
  // app has not pulled them out of the DOM itself
  function groupLive (index) {
    var g = _group;
    return !!g.copies[index] || g.items[index].parentNode !== null;
  }

  function groupDetails () {
    var g = _group;
    return g.items.map(function (item, index) {
      var moved = groupMoved(index);
      return {
        item: item,
        copy: g.copies[index] || null,
        source: g.sources[index],
        sibling: g.siblings[index],
        container: getParent(moved),
        alive: isAttached(item)
      };
    });
  }

  function renderGroupMirror () {
    var g = _group;
    if (g.mirror) {
      return;
    }
    var primaryRect = g.items[0].getBoundingClientRect();
    var wrapper = doc.createElement('div');
    wrapper.className = 'gu-mirror gu-group-mirror';
    wrapper.style.width = getRectWidth(primaryRect) + 'px';
    g.items.forEach(function (item) {
      // cloneNode copies markup only; listeners attached to the card stay on
      // the card and are never duplicated onto the mirror
      var clone = item.cloneNode(true);
      classes.rm(clone, 'gu-transit');
      classes.rm(clone, 'gu-mirror');
      classes.add(clone, 'gu-group-card');
      wrapper.appendChild(clone);
      drake.emit('cloned', clone, item, 'mirror');
    });
    o.mirrorContainer.appendChild(wrapper);
    wrapper.style.left = primaryRect.left + 'px';
    wrapper.style.top = primaryRect.top + 'px';
    touchy(documentElement, 'add', 'mousemove', groupDrag);
    classes.add(o.mirrorContainer, 'gu-unselectable');
    g.mirror = wrapper;
  }

  function removeGroupMirror () {
    var g = _group;
    if (g.mirror) {
      classes.rm(o.mirrorContainer, 'gu-unselectable');
      touchy(documentElement, 'remove', 'mousemove', groupDrag);
      var parent = getParent(g.mirror);
      if (parent) {
        parent.removeChild(g.mirror);
      }
      g.mirror = null;
    }
  }

  // every card must pass `accepts` against the same target before it counts
  function computeGroupPlan (target, elementBehindCursor, x, y, anchorOverride) {
    var g = _group;
    if (!isContainer(target)) {
      return null;
    }
    var immediate = getImmediateChild(target, elementBehindCursor);
    var anchor;
    if (anchorOverride !== void 0) {
      anchor = anchorOverride;
    } else {
      anchor = immediate !== null ? getReference(target, immediate, x, y) : null;
    }
    var index;
    for (index = 0; index < g.items.length; index++) {
      if (!isAttached(g.items[index])) {
        continue; // the app removed this card; nothing to place
      }
      var accepted = o.accepts(groupMoved(index), target, g.sources[index], anchor);
      if (!accepted) {
        return null;
      }
    }

    // derive a per-card reference while skipping group members, keeping order
    var references = new Array(g.items.length);
    var reference = anchor;
    for (index = 0; index < g.items.length; index++) {
      while (reference && g.items.indexOf(reference) !== -1) {
        reference = nextEl(reference);
      }
      references[index] = reference;
      if (reference) {
        reference = nextEl(reference);
      }
    }
    return { target: target, anchor: anchor, references: references };
  }

  function findGroupDropTarget (elementBehindCursor, x, y) {
    var g = _group;
    var target = elementBehindCursor;
    g.plan = null;
    while (target) {
      if (isContainer(target)) {
        var plan = computeGroupPlan(target, elementBehindCursor, x, y);
        if (plan) {
          g.plan = plan;
          return target;
        }
      }
      target = getParent(target);
    }
    return null;
  }

  function applyGroupPlan (plan) {
    var g = _group;
    g.items.forEach(function (item, index) {
      if (g.copies[index]) {
        return; // copies only enter the DOM on drop; originals stay put
      }
      if (!isAttached(item)) {
        return; // app removed this card mid-drag
      }
      var reference = plan.references[index];
      // the app may have removed or relocated the reference while dragging
      var validReference = reference !== null && isAttached(reference) && reference.parentNode === plan.target;
      var resolved = validReference ? reference : null;
      if (item.parentNode === plan.target && nextEl(item) === resolved) {
        return;
      }
      if (resolved === null) {
        plan.target.appendChild(item);
      } else {
        plan.target.insertBefore(item, resolved);
      }
    });
  }

  function groupDrag (e) {
    var g = _group;
    if (!g.mirror) {
      return;
    }
    e.preventDefault();

    var clientX = getCoord('clientX', e) || 0;
    var clientY = getCoord('clientY', e) || 0;
    g.mirror.style.left = (clientX - g.offsetX) + 'px';
    g.mirror.style.top = (clientY - g.offsetY) + 'px';

    var elementBehindCursor = getElementBehindPoint(g.mirror, clientX, clientY);
    var dropTarget = findGroupDropTarget(elementBehindCursor, clientX, clientY);
    var changed = dropTarget !== null && dropTarget !== g.lastDropTarget;
    if (changed || dropTarget === null) {
      if (g.lastDropTarget) {
        groupEmitOverOut('out', g.lastDropTarget);
      }
      g.lastDropTarget = dropTarget;
      if (changed) {
        groupEmitOverOut('over', dropTarget);
      }
    }
    if (!dropTarget) {
      return;
    }
    var plan = g.plan;
    applyGroupPlan(plan);
    if (changed || g.lastAnchor !== plan.anchor) {
      g.lastAnchor = plan.anchor;
      g.items.forEach(function (item, index) {
        if (groupLive(index)) {
          drake.emit('shadow', groupMoved(index), dropTarget, g.sources[index]);
        }
      });
      drake.emit('group:shadow', g.items.slice(), dropTarget, g.sources.slice(), groupDetails(), plan.references.slice());
    }
  }

  function groupEmitOverOut (type, container) {
    var g = _group;
    g.items.forEach(function (item, index) {
      if (!groupLive(index)) {
        return; // the app removed this card; it has no live placement
      }
      drake.emit(type, groupMoved(index), container, g.sources[index]);
    });
    drake.emit('group:' + type, g.items.slice(), container, g.sources.slice(), groupDetails());
  }

  function endGroup () {
    var g = _group;
    if (g.committed) {
      return; // a terminal action triggered this re-entrantly through an event
    }
    if (g.plan && groupDrop(g.plan.target)) {
      return;
    }
    // the previewed plan was rejected at drop time; do not treat it as a drop
    g.plan = null;
    if (o.removeOnSpill) {
      emitGroupSpill('remove');
      if (!g.committed) { groupRemove(); }
    } else {
      emitGroupSpill(o.revertOnSpill ? 'revert' : 'cancel');
      if (!g.committed) { groupCancel(o.revertOnSpill); }
    }
  }

  function releaseGroup (e) {
    var g = _group;
    if (g.committed) {
      return;
    }
    var clientX = getCoord('clientX', e) || 0;
    var clientY = getCoord('clientY', e) || 0;
    var elementBehindCursor = getElementBehindPoint(g.mirror, clientX, clientY);
    var dropTarget = findGroupDropTarget(elementBehindCursor, clientX, clientY);
    if (dropTarget && groupDrop(dropTarget)) {
      return;
    }
    if (o.removeOnSpill) {
      emitGroupSpill('remove');
      if (!g.committed) { groupRemove(); }
    } else {
      emitGroupSpill(o.revertOnSpill ? 'revert' : 'cancel');
      if (!g.committed) { groupCancel(o.revertOnSpill); }
    }
  }

  function emitGroupSpill (action) {
    var g = _group;
    drake.emit('group:spill', g.items.slice(), g.sources.slice(), groupDetails(), { action: action });
  }

  function groupDrop (target) {
    var g = _group;
    if (g.committed) {
      return false; // a terminal action is already in progress (e.g. re-entrant cancel())
    }
    // revalidate against the anchor that was previewed; DOM may have changed
    var anchor = g.plan ? g.plan.anchor : void 0;
    var plan = computeGroupPlan(target, g.mirror || doc.body, 0, 0, anchor);
    if (!plan) {
      // target stopped accepting the group after the app changed the DOM;
      // refuse rather than drop half of the selection
      drake.emit('group:drop:rejected', g.items.slice(), target, g.sources.slice(), groupDetails());
      return false;
    }
    applyGroupPlan(plan);
    g.copies.forEach(function (copy, index) {
      if (!copy || !isAttached(g.items[index])) {
        return;
      }
      var node = copy;
      classes.rm(node, 'gu-transit');
      var reference = plan.references[index];
      if (reference === null || !isAttached(reference) || reference.parentNode !== target) {
        target.appendChild(node);
      } else {
        target.insertBefore(node, reference);
      }
    });
    g.committed = true;
    g.items.forEach(function (item, index) {
      if (!groupLive(index)) {
        return; // the app already removed this card; nothing was dropped
      }
      drake.emit('drop', groupMoved(index), target, g.sources[index], plan.references[index]);
    });
    drake.emit(
      'group:drop',
      g.items.slice(),
      target,
      g.sources.slice(),
      groupDetails(),
      plan.references.slice()
    );
    cleanupGroup();
    return true;
  }

  function groupRemove () {
    var g = _group;
    if (g.committed) {
      return;
    }
    var containers = [];
    g.items.forEach(function (item, index) {
      if (!groupLive(index)) {
        containers[index] = null;
        return; // the app already removed this card
      }
      var moved = groupMoved(index);
      var parent = getParent(moved);
      containers[index] = parent;
      if (parent) {
        parent.removeChild(moved);
      }
      // copies have no stable DOM home, so their removal stays a cancellation
      drake.emit(g.copies[index] ? 'cancel' : 'remove', moved, parent, g.sources[index]);
    });
    g.committed = true;
    drake.emit('group:remove', g.items.slice(), containers, g.sources.slice(), groupDetails());
    cleanupGroup();
  }

  // build the whole rollback first and refuse everything if a single card has
  // nowhere to go: a failed restore must never move half of the group
  function buildRevertPlan () {
    var g = _group;
    var actions = [];
    var i;
    for (i = 0; i < g.items.length; i++) {
      if (g.copies[i]) {
        actions.push({ kind: 'removeCopy', copy: g.copies[i], container: null });
        continue;
      }
      var item = g.items[i];
      if (item.parentNode === null) {
        continue; // the app explicitly removed this card from the DOM
      }
      var source = g.sources[i];
      // a card that is still parented but off-document is riding inside a
      // destroyed origin container, so ask the app for a recovery container
      var container = isAttached(source) ? source : recoverContainer(item, source, i);
      if (!isAttached(container)) {
        return null;
      }
      var reference = resolveRevertAnchor(i, container);
      actions.push({ kind: 'insert', item: item, container: container, reference: reference });
    }

    // a card whose anchor was lost adopts the nearest later surviving anchor
    // within the same container, so the original group order is preserved
    var carry = null;
    var carryContainer = null;
    for (i = actions.length - 1; i >= 0; i--) {
      var action = actions[i];
      if (action.container !== carryContainer) {
        carry = null;
        carryContainer = action.container;
      }
      if (action.kind === 'insert') {
        if (action.reference) {
          carry = action.reference;
        } else {
          action.reference = carry; // stays null when nothing later anchors the run
        }
      }
    }
    return { actions: actions };
  }

  // follow the frozen sibling chain across other group cards, then verify the
  // anchor still lives in the container we are restoring into
  function resolveRevertAnchor (index, container) {
    var g = _group;
    var anchor = g.siblings[index];
    var hops = 0;
    while (anchor && g.items.indexOf(anchor) !== -1 && hops < g.items.length) {
      anchor = g.siblings[g.items.indexOf(anchor)];
      hops++;
    }
    if (anchor && isAttached(anchor) && anchor.parentNode === container) {
      return anchor;
    }
    return null;
  }

  function recoverContainer (item, source, index) {
    if (typeof o.revertContainer !== 'function') {
      return null;
    }
    var container = o.revertContainer(item, source, index);
    return isAttached(container) ? container : null;
  }

  function commitRevertPlan (plan) {
    plan.actions.forEach(function (action) {
      if (action.kind === 'removeCopy') {
        var copyParent = getParent(action.copy);
        if (copyParent) {
          copyParent.removeChild(action.copy);
        }
      } else if (action.reference === null) {
        action.container.appendChild(action.item);
      } else {
        action.container.insertBefore(action.item, action.reference);
      }
    });
  }

  function groupCancel (reverts) {
    var g = _group;
    if (g.committed) {
      return; // terminal action already running; rejected cancels stay retryable
    }
    if (!reverts) {
      if (g.plan) {
        g.committed = true;
        g.items.forEach(function (item, index) {
          if (!groupLive(index)) {
            return;
          }
          drake.emit('drop', groupMoved(index), g.plan.target, g.sources[index], g.plan.references[index]);
        });
        drake.emit(
          'group:drop',
          g.items.slice(),
          g.plan.target,
          g.sources.slice(),
          groupDetails(),
          g.plan.references.slice()
        );
      } else {
        emitGroupCancel(false);
      }
      cleanupGroup();
      return;
    }
    var plan = buildRevertPlan();
    if (!plan) {
      // keep the drag alive; nothing has been moved
      drake.emit(
        'group:cancel:rejected',
        g.items.slice(),
        g.sources.slice(),
        groupDetails(),
        { reason: 'unrecoverable-container' }
      );
      return;
    }
    commitRevertPlan(plan);
    g.committed = true;
    emitGroupCancel(true);
    cleanupGroup();
  }

  function emitGroupCancel (reverted) {
    var g = _group;
    g.items.forEach(function (item, index) {
      if (!groupLive(index)) {
        return; // the app already removed this card
      }
      var moved = groupMoved(index);
      var container = getParent(moved) || g.sources[index];
      drake.emit('cancel', moved, container, g.sources[index]);
    });
    drake.emit(
      'group:cancel',
      g.items.slice(),
      g.sources.slice(),
      groupDetails(),
      { reverted: reverted }
    );
  }

  function cleanupGroup () {
    var g = _group;
    ungrab();
    removeGroupMirror();
    g.items.forEach(function (item, index) {
      classes.rm(item, 'gu-transit');
      if (g.copies[index] && !g.committed) {
        var parent = getParent(g.copies[index]);
        if (parent) {
          parent.removeChild(g.copies[index]);
        }
      }
    });
    drake.dragging = false;
    if (g.lastDropTarget) {
      g.items.forEach(function (item, index) {
        if (groupLive(index)) {
          drake.emit('out', groupMoved(index), g.lastDropTarget, g.sources[index]);
        }
      });
      drake.emit('group:out', g.items.slice(), g.lastDropTarget, g.sources.slice(), groupDetails());
    }
    g.items.forEach(function (item) {
      drake.emit('dragend', item);
    });
    drake.emit('group:dragend', g.items.slice(), g.sources.slice(), groupDetails());
    _group = null;
    _source = _item = null;
  }
}

function isAttached (el) {
  if (!el || el.nodeType !== 1) {
    return false;
  }
  if (doc.contains) {
    return doc.contains(el);
  }
  var node = el;
  while (node && node.parentNode) {
    node = node.parentNode;
  }
  return node === doc;
}

function touchy (el, op, type, fn) {
  var touch = {
    mouseup: 'touchend',
    mousedown: 'touchstart',
    mousemove: 'touchmove'
  };
  var pointers = {
    mouseup: 'pointerup',
    mousedown: 'pointerdown',
    mousemove: 'pointermove'
  };
  var microsoft = {
    mouseup: 'MSPointerUp',
    mousedown: 'MSPointerDown',
    mousemove: 'MSPointerMove'
  };
  if (global.navigator.pointerEnabled) {
    crossvent[op](el, pointers[type], fn);
  } else if (global.navigator.msPointerEnabled) {
    crossvent[op](el, microsoft[type], fn);
  } else {
    crossvent[op](el, touch[type], fn);
    crossvent[op](el, type, fn);
  }
}

function whichMouseButton (e) {
  if (e.touches !== void 0) { return e.touches.length; }
  if (e.which !== void 0 && e.which !== 0) { return e.which; } // see https://github.com/bevacqua/dragula/issues/261
  if (e.buttons !== void 0) { return e.buttons; }
  var button = e.button;
  if (button !== void 0) { // see https://github.com/jquery/jquery/blob/99e8ff1baa7ae341e94bb89c3e84570c7c3ad9ea/src/event.js#L573-L575
    return button & 1 ? 1 : button & 2 ? 3 : (button & 4 ? 2 : 0);
  }
}

function getOffset (el) {
  var rect = el.getBoundingClientRect();
  return {
    left: rect.left + getScroll('scrollLeft', 'pageXOffset'),
    top: rect.top + getScroll('scrollTop', 'pageYOffset')
  };
}

function getScroll (scrollProp, offsetProp) {
  if (typeof global[offsetProp] !== 'undefined') {
    return global[offsetProp];
  }
  if (documentElement.clientHeight) {
    return documentElement[scrollProp];
  }
  return doc.body[scrollProp];
}

function getElementBehindPoint (point, x, y) {
  point = point || {};
  var state = point.className || '';
  var el;
  point.className += ' gu-hide';
  el = doc.elementFromPoint(x, y);
  point.className = state;
  return el;
}

function never () { return false; }
function always () { return true; }
function getRectWidth (rect) { return rect.width || (rect.right - rect.left); }
function getRectHeight (rect) { return rect.height || (rect.bottom - rect.top); }
function getParent (el) { return el.parentNode === doc ? null : el.parentNode; }
function isInput (el) { return el.tagName === 'INPUT' || el.tagName === 'TEXTAREA' || el.tagName === 'SELECT' || isEditable(el); }
function isEditable (el) {
  if (!el) { return false; } // no parents were editable
  if (el.contentEditable === 'false') { return false; } // stop the lookup
  if (el.contentEditable === 'true') { return true; } // found a contentEditable element in the chain
  return isEditable(getParent(el)); // contentEditable is set to 'inherit'
}

function nextEl (el) {
  return el.nextElementSibling || manually();
  function manually () {
    var sibling = el;
    do {
      sibling = sibling.nextSibling;
    } while (sibling && sibling.nodeType !== 1);
    return sibling;
  }
}

function getEventHost (e) {
  // on touchend event, we have to use `e.changedTouches`
  // see http://stackoverflow.com/questions/71925636/touchend-event-properties
  // see https://github.com/bevacqua/dragula/issues/34
  if (e.targetTouches && e.targetTouches.length) {
    return e.targetTouches[0];
  }
  if (e.changedTouches && e.changedTouches.length) {
    return e.changedTouches[0];
  }
  return e;
}

function getCoord (coord, e) {
  var host = getEventHost(e);
  var missMap = {
    pageX: 'clientX', // IE8
    pageY: 'clientY' // IE8
  };
  if (coord in missMap && !(coord in host) && missMap[coord] in host) {
    coord = missMap[coord];
  }
  return host[coord];
}

module.exports = dragula;
