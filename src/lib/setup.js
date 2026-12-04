import _setupEvents from './events';
import _defaults from './defaults';
import _shared from './shared';

const _methods = ['mainElement', 'ptrElement', 'triggerElement'];

export default options => {
  const _handler = {};

  // merge options with defaults
  Object.keys(_defaults).forEach(key => {
    _handler[key] = options[key] || _defaults[key];
  });

  // normalize timeout value, even if it is zero
  _handler.refreshTimeout = typeof options.refreshTimeout === 'number'
    ? options.refreshTimeout
    : _defaults.refreshTimeout;

  // normalize elements
  _methods.forEach(method => {
    if (typeof _handler[method] === 'string') {
      _handler[method] = document.querySelector(_handler[method]);
    }
  });

  // per-instance gesture/refresh state so several areas can pull and refresh
  // at the same time without blocking each other
  _handler.state = 'pending';
  _handler.pullStartY = null;
  _handler.pullMoveY = null;
  _handler.dist = 0;
  _handler.distResisted = 0;
  _handler.distExtra = 0;
  _handler.resetTimeout = null;
  _handler.refreshTimeoutId = null;
  // bumped on destroy; invalidates late onRefresh completions of old lives
  _handler.lifecycle = 0;
  _handler.finished = false;
  // the gesture currently owned by this handler, if any
  _handler.gesture = null;

  // attach events lazily
  if (!_shared.events) {
    _shared.events = _setupEvents();
  }

  _handler.contains = target => {
    return _handler.triggerElement.contains(target);
  };

  _handler.destroy = () => {
    // drop a pull that has not fired a refresh yet; a running refresh stays
    // pending but its completion becomes a no-op through the lifecycle token
    if (_handler.gesture) {
      _handler.gesture.cancelled = true;
      _handler.gesture = null;
    }

    clearTimeout(_handler.resetTimeout);
    clearTimeout(_handler.refreshTimeoutId);
    _handler.lifecycle += 1;
    _handler.finished = true;

    // remove the indicator immediately
    if (_handler.ptrElement && _handler.ptrElement.parentNode) {
      _handler.ptrElement.parentNode.removeChild(_handler.ptrElement);
    }
    _handler.ptrElement = null;
    _handler.state = 'pending';

    // remove handler from shared state
    const offset = _shared.handlers.indexOf(_handler);
    if (offset !== -1) {
      _shared.handlers.splice(offset, 1);
    }
  };

  return _handler;
};
