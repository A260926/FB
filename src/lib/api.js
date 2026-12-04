import _shared from './shared';

function setupDOM(handler) {
  if (!handler.ptrElement) {
    const ptr = document.createElement('div');

    if (handler.mainElement !== document.body) {
      handler.mainElement.parentNode.insertBefore(ptr, handler.mainElement);
    } else {
      document.body.insertBefore(ptr, document.body.firstChild);
    }

    ptr.classList.add(`${handler.classPrefix}ptr`);
    ptr.innerHTML = handler.getMarkup()
      .replace(/__PREFIX__/g, handler.classPrefix);

    handler.ptrElement = ptr;

    if (typeof handler.onInit === 'function') {
      handler.onInit(handler);
    }

    // Add the css styles to the style node, and then
    // insert it into the dom
    if (!_shared.styleEl) {
      _shared.styleEl = document.createElement('style');
      _shared.styleEl.setAttribute('id', 'pull-to-refresh-js-style');

      document.head.appendChild(_shared.styleEl);
    }

    _shared.styleEl.textContent = handler.getStyles()
      .replace(/__PREFIX__/g, handler.classPrefix)
      .replace(/\s+/g, ' ');
  }

  return handler;
}

function onReset(handler) {
  // a destroyed area or an area that started another refresh must not be
  // torn down by a late completion
  if (!handler.ptrElement || handler.state === 'refreshing') return;

  handler.ptrElement.classList.remove(`${handler.classPrefix}refresh`);
  handler.ptrElement.style[handler.cssProp] = '0px';

  clearTimeout(handler.resetTimeout);
  handler.resetTimeout = setTimeout(() => {
    // a new gesture may have reused the indicator while it was collapsing
    if (!handler.ptrElement || handler.state !== 'pending') return;

    if (handler.ptrElement.parentNode) {
      handler.ptrElement.parentNode.removeChild(handler.ptrElement);
    }
    handler.ptrElement = null;
  }, handler.refreshTimeout);
}

function update(handler) {
  const iconEl = handler.ptrElement.querySelector(`.${handler.classPrefix}icon`);
  const textEl = handler.ptrElement.querySelector(`.${handler.classPrefix}text`);

  if (iconEl) {
    if (handler.state === 'refreshing') {
      iconEl.innerHTML = handler.iconRefreshing;
    } else {
      iconEl.innerHTML = handler.iconArrow;
    }
  }

  if (textEl) {
    if (handler.state === 'releasing') {
      textEl.innerHTML = handler.instructionsReleaseToRefresh;
    }

    if (handler.state === 'pulling' || handler.state === 'pending') {
      textEl.innerHTML = handler.instructionsPullToRefresh;
    }

    if (handler.state === 'refreshing') {
      textEl.innerHTML = handler.instructionsRefreshing;
    }
  }
}

export default {
  setupDOM,
  onReset,
  update,
};
