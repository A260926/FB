'use strict';

var crossvent = require('crossvent');
var sortable = $('sortable');

dragula([$('left-defaults'), $('right-defaults')]);
dragula([$('left-copy'), $('right-copy')], { copy: true });
dragula([$('left-events'), $('right-events')])
  .on('drag', function (el) {
    el.className = el.className.replace('ex-moved', '');
  })
  .on('drop', function (el) {
    el.className += ' ex-moved';
  })
  .on('over', function (el, container) {
    container.className += ' ex-over';
  })
  .on('out', function (el, container) {
    container.className = container.className.replace('ex-over', '');
  });
dragula([$('left-rollbacks'), $('right-rollbacks')], { revertOnSpill: true });
dragula([$('left-lovehandles'), $('right-lovehandles')], {
  moves: function (el, container, handle) {
    return handle.classList.contains('handle');
  }
});

dragula([$('left-rm-spill'), $('right-rm-spill')], { removeOnSpill: true });
dragula([$('left-copy-1tomany'), $('right-copy-1tomany')], {
  copy: function (el, source) {
    return source === $('left-copy-1tomany');
  },
  accepts: function (el, target) {
    return target !== $('left-copy-1tomany');
  }
});

// content layout editor: hold Alt mid-drag to copy, release Alt to move again
var layoutOptions = {
  copyOnAlt: false,
  copySortSource: true
};
var layoutDrake = dragula([$('left-layout'), $('right-layout')], layoutOptions);
var layoutToggle = $('layout-toggle');
var layoutEffect = $('layout-effect');
crossvent.add(layoutToggle, 'change', function () {
  // the same options object is consulted on every drag, so this flips new drags
  layoutOptions.copyOnAlt = layoutToggle.checked;
  layoutEffect.textContent = layoutToggle.checked ? 'On: hold Alt while dragging to copy' : 'Off: move only';
});
layoutDrake.on('effectchange', function (effect, node) {
  var label = node.textContent.trim();
  if (effect === 'copy') {
    layoutEffect.textContent = 'Effect: copy (new clone of ' + label + ')';
  } else {
    layoutEffect.textContent = 'Effect: move (original block ' + label + ')';
  }
});
layoutDrake.on('dragend', function () {
  layoutEffect.textContent = layoutOptions.copyOnAlt ? 'On: hold Alt while dragging to copy' : 'Off: move only';
});

dragula([sortable]);

crossvent.add(sortable, 'click', clickHandler);

function clickHandler (e) {
  var target = e.target;
  if (target === sortable) {
    return;
  }
  target.innerHTML += ' [click!]';

  setTimeout(function () {
    target.innerHTML = target.innerHTML.replace(/ \[click!\]/g, '');
  }, 500);
}

function $ (id) {
  return document.getElementById(id);
}
