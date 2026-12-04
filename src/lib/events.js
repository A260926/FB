import _ptr from './api';
import _shared from './shared';

const SCROLLABLE_OVERFLOW = ['auto', 'scroll', 'overlay'];

function screenY(event) {
  if (_shared.pointerEventsEnabled && _shared.supportsPointerEvents) {
    return event.screenY;
  }
  return event.touches[0].screenY;
}

function isVerticalScrollable(el) {
  if (!el || el.nodeType !== 1) return false;

  const { overflowY } = window.getComputedStyle(el);
  return SCROLLABLE_OVERFLOW.indexOf(overflowY) !== -1;
}

// pick the innermost registered area whose triggerElement owns the target;
// registration order must not influence which area answers the gesture
function resolveHandler(target) {
  let node = target;

  while (node && node.nodeType === 1) {
    for (let i = _shared.handlers.length - 1; i >= 0; i -= 1) {
      if (_shared.handlers[i].triggerElement === node) {
        return _shared.handlers[i];
      }
    }
    node = node.parentNode;
  }

  return null;
}

// a scroll container between the gesture start point and the area's
// triggerElement that is not at its top keeps the whole gesture native
function hasScrollingAncestor(target, triggerElement) {
  let node = target;

  while (node && node !== triggerElement) {
    if (isVerticalScrollable(node) && node.scrollTop > 0) {
      return true;
    }
    node = node.parentNode;
  }

  return false;
}

// one gesture per finger/pointer, so two areas can be driven independently
// and a second contact or a cancel only disturbs the gesture it belongs to
function createGesture(event, handler) {
  const gesture = {
    id: event.pointerId !== undefined
      ? event.pointerId
      : event.touches[0].identifier,
    handler,
    enabled: false,
    cancelled: false,
  };

  // ownership is decided once, at gesture start, and never changes: either
  // the area refuses the pull or a scrolled ancestor owns the gesture
  if (!handler.shouldPullToRefresh()
    || hasScrollingAncestor(event.target, handler.triggerElement)) {
    gesture.cancelled = true;
    return gesture;
  }

  gesture.enabled = true;
  return gesture;
}

export default () => {
  // keyed by pointer/touch identifier
  const _gestures = Object.create(null);

  function identifierOf(event) {
    if (event.pointerId !== undefined) {
      return event.pointerId;
    }
    if (event.changedTouches && event.changedTouches.length) {
      return event.changedTouches[0].identifier;
    }
    return event.touches[0].identifier;
  }

  function gestureFor(event) {
    return _gestures[identifierOf(event)];
  }

  function collapsePull(gesture) {
    const target = gesture.handler;
    gesture.cancelled = true;
    delete _gestures[gesture.id];

    if (!target) return;
    if (target.gesture === gesture) {
      target.gesture = null;
    }

    // a refresh already in flight is left alone; only the pull is undone
    if (target.ptrElement && target.state !== 'refreshing') {
      target.ptrElement.classList.remove(`${target.classPrefix}pull`);
      target.ptrElement.classList.remove(`${target.classPrefix}release`);
      target.ptrElement.style[target.cssProp] = '0px';
      target.state = 'pending';
      target.pullStartY = target.pullMoveY = null;
      target.dist = target.distResisted = 0;

      clearTimeout(target.resetTimeout);
      target.resetTimeout = setTimeout(() => {
        if (target.ptrElement && target.state === 'pending') {
          _ptr.onReset(target);
        }
      }, 500);
    }
  }

  function _onStart(e) {
    const identifier = identifierOf(e);

    if (_gestures[identifier] !== undefined) return;

    const liveGestures = Object.keys(_gestures)
      .map(key => _gestures[key])
      .filter(gesture => gesture.enabled);

    // a second contact cancels every pull in progress without firing a
    // refresh; areas already refreshing keep waiting for their completion
    if (liveGestures.length) {
      liveGestures.forEach(gesture => {
        if (gesture.handler.state === 'refreshing') {
          if (gesture.handler.gesture === gesture) {
            gesture.handler.gesture = null;
          }
          gesture.cancelled = true;
          delete _gestures[gesture.id];
        } else {
          collapsePull(gesture);
        }
      });
      _gestures[identifier] = { id: identifier, handler: null, enabled: false, cancelled: true };
      return;
    }

    const handler = resolveHandler(e.target);

    if (!handler) {
      _gestures[identifier] = { id: identifier, handler: null, enabled: false, cancelled: true };
      return;
    }

    const gesture = createGesture(e, handler);
    _gestures[identifier] = gesture;
    handler.gesture = gesture;

    // the indicator is mounted even when the gesture stays native, matching
    // the single-area behaviour; it is simply never pulled and unmounts later
    _ptr.setupDOM(handler);
    clearTimeout(handler.resetTimeout);
    _ptr.update(handler);

    if (gesture.cancelled) {
      handler.resetTimeout = setTimeout(() => {
        if (handler.ptrElement && handler.state === 'pending') {
          _ptr.onReset(handler);
        }
      }, 500);
      return;
    }

    handler.pullStartY = screenY(e);
  }

  function _onMove(e) {
    const gesture = gestureFor(e);

    if (!gesture || gesture.cancelled) {
      return;
    }

    const target = gesture.handler;

    if (!target || !target.ptrElement) {
      return;
    }

    target.pullMoveY = screenY(e);

    if (target.state === 'refreshing') {
      if (e.cancelable && target.shouldPullToRefresh() && target.pullStartY < target.pullMoveY) {
        e.preventDefault();
      }

      return;
    }

    if (target.state === 'pending') {
      target.ptrElement.classList.add(`${target.classPrefix}pull`);
      target.state = 'pulling';
      _ptr.update(target);
    }

    target.dist = target.pullMoveY - target.pullStartY;
    target.distExtra = target.dist - target.distIgnore;

    if (target.distExtra > 0) {
      if (e.cancelable) {
        e.preventDefault();
      }

      target.ptrElement.style[target.cssProp] = `${target.distResisted}px`;

      target.distResisted = target.resistanceFunction(target.distExtra / target.distThreshold)
        * Math.min(target.distMax, target.distExtra);

      if (target.state === 'pulling' && target.distResisted > target.distThreshold) {
        target.ptrElement.classList.add(`${target.classPrefix}release`);
        target.state = 'releasing';
        _ptr.update(target);
      }

      if (target.state === 'releasing' && target.distResisted < target.distThreshold) {
        target.ptrElement.classList.remove(`${target.classPrefix}release`);
        target.state = 'pulling';
        _ptr.update(target);
      }
    }
  }

  function finishRefresh(handler) {
    if (handler.finished) return;
    handler.finished = true;

    handler.state = 'pending';
    _ptr.onReset(handler);
  }

  function _onEnd(e) {
    const gesture = gestureFor(e);

    if (!gesture || gesture.cancelled) {
      if (gesture) delete _gestures[gesture.id];
      return;
    }

    const target = gesture.handler;
    delete _gestures[gesture.id];
    target.gesture = null;

    if (!target.ptrElement) {
      return;
    }

    // wait 1/2 sec before unmounting an indicator that never got pulled
    clearTimeout(target.resetTimeout);
    target.resetTimeout = setTimeout(() => {
      if (target.ptrElement && target.state === 'pending') {
        _ptr.onReset(target);
      }
    }, 500);

    if (target.state === 'releasing' && target.distResisted > target.distThreshold) {
      target.state = 'refreshing';

      target.ptrElement.style[target.cssProp] = `${target.distReload}px`;
      target.ptrElement.classList.add(`${target.classPrefix}refresh`);

      const lifecycle = target.lifecycle;
      target.finished = false;

      target.refreshTimeoutId = setTimeout(() => {
        // the area may have been destroyed and replaced while waiting
        if (target.lifecycle !== lifecycle) return;

        let retval;

        try {
          retval = target.onRefresh(() => {
            if (target.lifecycle === lifecycle) finishRefresh(target);
          });
        } catch (err) {
          // a synchronous throw collapses this area but leaves the rest alive
          if (target.lifecycle === lifecycle) finishRefresh(target);
          return;
        }

        if (retval && typeof retval.then === 'function') {
          retval.then(
            () => {
              if (target.lifecycle === lifecycle) finishRefresh(target);
            },
            () => {
              if (target.lifecycle === lifecycle) finishRefresh(target);
            },
          );
        }

        // no promise and no callback argument: nothing else will finish it
        if (!retval && !target.onRefresh.length) {
          if (target.lifecycle === lifecycle) finishRefresh(target);
        }
      }, target.refreshTimeout);
    } else {
      if (target.state === 'refreshing') {
        return;
      }

      target.ptrElement.style[target.cssProp] = '0px';
      target.state = 'pending';
    }

    _ptr.update(target);

    target.ptrElement.classList.remove(`${target.classPrefix}release`);
    target.ptrElement.classList.remove(`${target.classPrefix}pull`);

    target.pullStartY = target.pullMoveY = null;
    target.dist = target.distResisted = 0;
  }

  function _onCancel(e) {
    // touchcancel/pointercancel: collapse the pull, but a refresh already in
    // flight keeps running until its own completion arrives
    const gesture = gestureFor(e);

    if (!gesture) return;

    collapsePull(gesture);
  }

  function _onScroll() {
    _shared.handlers.forEach(handler => {
      if (handler.ptrElement) {
        handler.mainElement.classList.toggle(
          `${handler.classPrefix}top`,
          handler.shouldPullToRefresh(),
        );
      }
    });
  }

  const _passiveSettings = _shared.supportsPassive
    ? { passive: _shared.passive || false }
    : undefined;

  if (_shared.pointerEventsEnabled && _shared.supportsPointerEvents) {
    window.addEventListener('pointerup', _onEnd);
    window.addEventListener('pointerdown', _onStart);
    window.addEventListener('pointermove', _onMove, _passiveSettings);
    window.addEventListener('pointercancel', _onCancel);
  } else {
    window.addEventListener('touchend', _onEnd);
    window.addEventListener('touchstart', _onStart);
    window.addEventListener('touchmove', _onMove, _passiveSettings);
    window.addEventListener('touchcancel', _onCancel);
  }

  window.addEventListener('scroll', _onScroll);

  return {
    onTouchEnd: _onEnd,
    onTouchStart: _onStart,
    onTouchMove: _onMove,
    onTouchCancel: _onCancel,
    onScroll: _onScroll,

    destroy() {
      if (_shared.pointerEventsEnabled && _shared.supportsPointerEvents) {
        window.removeEventListener('pointerdown', _onStart);
        window.removeEventListener('pointerup', _onEnd);
        window.removeEventListener('pointermove', _onMove, _passiveSettings);
        window.removeEventListener('pointercancel', _onCancel);
      } else {
        window.removeEventListener('touchstart', _onStart);
        window.removeEventListener('touchend', _onEnd);
        window.removeEventListener('touchmove', _onMove, _passiveSettings);
        window.removeEventListener('touchcancel', _onCancel);
      }

      window.removeEventListener('scroll', _onScroll);
    },
  };
};
