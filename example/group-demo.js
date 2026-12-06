'use strict';

var crossvent = require('crossvent');
var dragula = require('..');

var left = $('gd-left');
var right = $('gd-right');
var recovery = $('gd-recovery');
var logEl = $('gd-log');
var selection = [];
var recoveryEnabled = true;

var drake = dragula([left, right, recovery], {
  accepts: function (el, target) {
    // a blocked card makes the whole group unwelcome in the right column
    if (target === right && el.className.indexOf('gd-blocked') !== -1) {
      return false;
    }
    return true;
  },
  revertContainer: function (el, source) {
    if (!recoveryEnabled) {
      return null;
    }
    log('revertContainer called for ' + el.textContent + ' (origin ' + (source && source.id) + ' missing)');
    return recovery;
  }
});

['group:drag', 'group:shadow', 'group:over', 'group:out', 'group:drop',
  'group:drop:rejected', 'group:cancel', 'group:cancel:rejected',
  'group:remove', 'group:spill', 'group:dragend'].forEach(function (type) {
  drake.on(type, function () {
    var details = arguments[3];
    var summary = '';
    if (Array.isArray(details)) {
      summary = details.map(function (d) {
        return d.item.textContent + '{' + (d.alive ? 'alive' : 'gone') +
          ', from #' + (d.source && d.source.id) +
          ', anchor ' + (d.sibling ? d.sibling.textContent : 'null') + '}';
      }).join(' | ');
    }
    log(type + (summary ? ' -> ' + summary : ''));
  });
});

// selecting cards is the application's job; dragula only gets the final set
crossvent.add(left, 'click', toggleSelection);
crossvent.add(right, 'click', toggleSelection);

// intercept native dragula grabs for selected cards and drive the group API.
// capture phase beats dragula's own documentElement mousedown listener
document.addEventListener('mousedown', function (e) {
  var cardEl = closestCard(e.target);
  if (!cardEl || selection.indexOf(cardEl) === -1) {
    return;
  }
  e.stopPropagation(); // keep dragula's single-card grab from firing
  var startX = e.clientX;
  var startY = e.clientY;
  var started = false;
  function onMove (ev) {
    if (!started && Math.abs(ev.clientX - startX) + Math.abs(ev.clientY - startY) > 4) {
      started = drake.startGroup(selection.slice(), ev);
    }
  }
  function onUp () {
    crossvent.remove(document, 'mousemove', onMove);
    crossvent.remove(document, 'mouseup', onUp);
  }
  crossvent.add(document, 'mousemove', onMove);
  crossvent.add(document, 'mouseup', onUp);
}, true);

crossvent.add(document, 'keydown', function (e) {
  if (e.key === 'Escape' && drake.dragging) {
    log('Escape -> drake.cancel(true)');
    drake.cancel(true);
  }
});

crossvent.add($('gd-insert'), 'click', function () {
  var el = makeCard('extra ' + Date.now() % 1000);
  left.appendChild(el);
  log('app inserted ' + el.textContent + ' into #gd-left');
});

crossvent.add($('gd-remove'), 'click', function () {
  var el = right.firstElementChild || left.firstElementChild;
  if (el) {
    el.parentNode.removeChild(el);
    var index = selection.indexOf(el);
    if (index !== -1) {
      selection.splice(index, 1);
    }
    log('app removed ' + el.textContent + ' mid-flight');
  }
});

crossvent.add($('gd-block'), 'click', function () {
  if (!selection.length) {
    log('select cards before toggling the block rule');
    return;
  }
  selection.forEach(function (el) {
    el.className = el.className.indexOf('gd-blocked') === -1
      ? el.className + ' gd-blocked'
      : el.className.replace(' gd-blocked', '').replace('gd-blocked', '').trim();
  });
  log('toggled gd-blocked on the selection');
});

crossvent.add($('gd-destroy'), 'click', function () {
  if (left.parentNode) {
    left.parentNode.removeChild(left);
    log('app destroyed the #gd-left container during the drag');
  }
});

crossvent.add($('gd-recovery-toggle'), 'click', function () {
  recoveryEnabled = !recoveryEnabled;
  $('gd-recovery-toggle').textContent = 'recovery container: ' + (recoveryEnabled ? 'ON' : 'OFF');
  log('recovery container ' + (recoveryEnabled ? 'enabled' : 'disabled'));
});

crossvent.add($('gd-clear'), 'click', function () {
  selection.forEach(function (el) { el.className = el.className.replace(' gd-selected', '').replace('gd-selected', '').trim(); });
  selection = [];
  log('selection cleared');
});

function toggleSelection (e) {
  var el = closestCard(e.target);
  if (!el || drake.dragging) {
    return;
  }
  var index = selection.indexOf(el);
  if (index === -1) {
    selection.push(el);
    el.className += ' gd-selected';
  } else {
    selection.splice(index, 1);
    el.className = el.className.replace(' gd-selected', '').replace('gd-selected', '').trim();
  }
  log('selection: ' + selection.map(function (item) { return item.textContent; }).join(', ') || '(empty)');
}

function closestCard (el) {
  while (el && el.className && el.className.indexOf('gd-card') === -1) {
    el = el.parentNode;
  }
  return el && el.nodeType === 1 ? el : null;
}

function makeCard (text) {
  var el = document.createElement('div');
  el.className = 'gd-card';
  el.textContent = text;
  return el;
}

function log (message) {
  var line = document.createElement('div');
  line.className = 'gd-log-line';
  line.textContent = message;
  logEl.insertBefore(line, logEl.firstChild);
  while (logEl.children.length > 40) {
    logEl.removeChild(logEl.lastChild);
  }
}

function $ (id) {
  return document.getElementById(id);
}
