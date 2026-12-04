const _shared = {
  // every registered refresh area; gestures never assume a single active one
  handlers: [],
  styleEl: null,
  events: null,
  passive: false,
  pointerEventsEnabled: false,
  supportsPassive: false,
  supportsPointerEvents: typeof window !== 'undefined' && !!window.PointerEvent,
};

try {
  window.addEventListener('test', null, {
    get passive() { // eslint-disable-line getter-return
      _shared.supportsPassive = true;
    },
  });
} catch (e) {
  // do nothing
}

export default _shared;
