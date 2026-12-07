// Behavioural tests for the drag-to-preview feature, exercised against the
// real `AnimateHeight` component in a DOM environment (jsdom + layout stubs).
//
// Run with: npm run test:height-drag
// The browser-level checks for an interrupted CSS transition live in
// cypress/e2e/height-drag.cy.js (see npm run test:height-drag:browser).

import assert from 'node:assert/strict';
import { createEnvironment, installGlobals, uninstallGlobals, setGeometry } from './environment.mjs';

globalThis.IS_REACT_ACT_ENVIRONMENT = true;

const env = createEnvironment();
installGlobals(env);

const React = await import('react');
const { createRoot } = await import('react-dom/client');
const { act } = React;
const AnimateHeightModule = await import('../../src/index.tsx');
const AnimateHeight = AnimateHeightModule.default;

const duration = 80;

function delay(ms) {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

async function settle(ms = 0) {
  await act(async () => {
    await delay(ms);
  });
}

function heightOf(element) {
  return parseFloat(element.style.height);
}

class Harness {
  constructor({ initialHeight = 0, accept = true, onDragEnd, strict = false } = {}) {
    this.log = { dragEnd: [], start: [], end: [] };
    this.heightRef = { current: initialHeight };
    this.accept = accept;
    this.onDragEnd = onDragEnd;
    this.handleA = React.createRef();
    this.handleB = React.createRef();
    this.handleRef = { current: null };
    this.contentRef = React.createRef();
    this.pageApi = {};

    const self = this;

    function App() {
      const [height, setHeight] = React.useState(initialHeight);
      const [handleSlot, setHandleSlot] = React.useState('a');
      const [contentKey, setContentKey] = React.useState(0);

      self.heightRef.current = height;
      self.pageApi.setHeight = setHeight;
      self.pageApi.setHandleSlot = setHandleSlot;
      self.pageApi.setContentKey = setContentKey;

      const activeHandle = handleSlot === 'a' ? self.handleA : self.handleB;

      // Keep the ref object the component reads in sync with the handle that
      // is actually rendered. Runs after commit, once refs are attached.
      React.useLayoutEffect(() => {
        self.handleRef.current = activeHandle.current;
      });

      return React.createElement(
        'div',
        { id: 'outer' },
        React.createElement(
          'div',
          { id: 'handle-slot' },
          handleSlot === 'a'
            ? React.createElement('button', { key: 'handle-a', id: 'handle-a', ref: self.handleA }, 'drag A')
            : React.createElement('button', { key: 'handle-b', id: 'handle-b', ref: self.handleB }, 'drag B'),
        ),
        React.createElement(
          'button',
          {
            id: 'external-collapse',
            onClick: () => setHeight(0),
          },
          'collapse from page',
        ),
        React.createElement(
          AnimateHeight,
          {
            id: 'panel',
            height,
            duration,
            contentRef: self.contentRef,
            dragHandleRef: self.handleRef,
            'aria-label': 'panel',
            onHeightAnimationStart: (h) => self.log.start.push(h),
            onHeightAnimationEnd: (h) => self.log.end.push(h),
            onHeightDragEnd: (h) => {
              self.log.dragEnd.push(h);
              if (self.onDragEnd) {
                self.onDragEnd(h, setHeight);
              }
              if (self.accept) {
                setHeight(h);
              }
            },
          },
          React.createElement(
            'div',
            {
              key: contentKey,
              id: 'content',
              style: { width: '100%' },
            },
            React.createElement('span', { id: 'content-text' }, 'sidebar text'),
          ),
        ),
      );
    }

    const element = strict ? React.createElement(React.StrictMode, null, React.createElement(App)) : React.createElement(App);

    this.container = env.document.createElement('div');
    env.document.body.appendChild(this.container);

    act(() => {
      this.root = createRoot(this.container);
      this.root.render(element);
    });

    this.panel = this.container.querySelector('#panel');
    this.content = this.contentRef.current;
    this.setNaturalHeight(300);
    this.setHandleSlot = (slot) => act(() => self.pageApi.setHandleSlot(slot));
  }

  get handle() {
    return this.handleRef.current;
  }

  setNaturalHeight(height) {
    setGeometry(this.content, { height });
  }

  // Simulates the browser delivering a ResizeObserver notification (without a
  // pointer move).
  triggerResize() {
    act(() => {
      env.ResizeObserver.trigger(this.content);
    });
  }

  // Simulates the pointer no longer being captured (before the browser
  // dispatches `lostpointercapture`).
  releaseCapture() {
    const pointerId = env.pointerIdOf(this.handle);

    if (pointerId !== undefined) {
      this.handle.releasePointerCapture(pointerId);
    }
  }

  collapseFromPage() {
    act(() => {
      this.container.querySelector('#external-collapse').click();
    });
  }

  pointerDown(init = {}) {
    return this.fire('pointerdown', init);
  }

  pointerMove(init = {}) {
    return this.fire('pointermove', init);
  }

  pointerUp(init = {}) {
    return this.fire('pointerup', init);
  }

  pointerCancel(init = {}) {
    return this.fire('pointercancel', init);
  }

  fire(type, init = {}) {
    let event;
    act(() => {
      event = env.firePointer(this.handle, type, { clientY: 0, ...init });
    });
    return event;
  }

  keyDown(key) {
    act(() => {
      this.handle.dispatchEvent(
        new env.window.KeyboardEvent('keydown', { key, bubbles: true }),
      );
    });
  }

  destroy() {
    act(() => {
      this.root.unmount();
    });
  }
}

function preview(harness) {
  return heightOf(harness.panel);
}

function isPreviewing(harness) {
  return harness.panel.style.transition === 'none';
}

const tests = [];
function test(name, fn) {
  tests.push({ name, fn });
}

// ------------------ Tests

test('a pointer drag previews relative to clientY, without duration or callbacks', async () => {
  const harness = new Harness({ initialHeight: 0 });
  harness.setNaturalHeight(300);

  harness.pointerDown({ clientY: 100 });
  assert.equal(isPreviewing(harness), true, 'preview disables transitions');
  assert.equal(preview(harness), 0, 'starts at the visible frame height (0)');
  assert.match(harness.panel.className, /rah-static/);

  harness.pointerMove({ clientY: 160 });
  assert.equal(preview(harness), 60, 'follows clientY delta');

  // X movement is irrelevant.
  harness.pointerMove({ clientY: 160, clientX: 400 });
  assert.equal(preview(harness), 60);

  harness.pointerMove({ clientY: 40 });
  assert.equal(preview(harness), 0, 'clamped to 0');

  harness.pointerMove({ clientY: 1000 });
  assert.equal(preview(harness), 300, 'clamped to natural content height');

  assert.deepEqual(harness.log.dragEnd, [], 'no commit while dragging');
  assert.deepEqual(harness.log.start, [], 'no animation callbacks during preview');
  assert.deepEqual(harness.log.end, [], 'no animation callbacks during preview');

  harness.destroy();
});

test('only the primary pointer and its primary button start a preview', async () => {
  const harness = new Harness({ initialHeight: 0 });
  harness.setNaturalHeight(300);

  harness.pointerDown({ clientY: 50, isPrimary: false });
  assert.equal(isPreviewing(harness), false);
  harness.pointerDown({ clientY: 50, button: 2 });
  assert.equal(isPreviewing(harness), false);

  harness.pointerDown({ clientY: 50, isPrimary: true, button: 0 });
  assert.equal(isPreviewing(harness), true);

  harness.destroy();
});

test('accepting the candidate commits it without flashing back to the old target', async () => {
  const harness = new Harness({ initialHeight: 0, accept: true });
  harness.setNaturalHeight(300);

  harness.pointerDown({ clientY: 100 });
  harness.pointerMove({ clientY: 180 });
  assert.equal(preview(harness), 80);

  harness.pointerUp({ clientY: 180 });
  assert.deepEqual(harness.log.dragEnd, [80], 'reports the previewed pixel height once');

  // The page adopted 80 synchronously. The transition must start from the
  // preview (never from the old controlled value 0 -> candidate 80).
  assert.equal(heightOf(harness.panel), 80, 'committed value is rendered right away');
  assert.match(harness.panel.className, /rah-animating/);
  assert.equal(isPreviewing(harness), false, 'preview is released');
  assert.deepEqual(harness.log.start, [80], 'animation starts from the committed value');

  // Restore timer must not run the rejected-candidate path.
  await settle(5);
  assert.equal(heightOf(harness.panel), 80);

  await settle(duration + 30);
  assert.equal(heightOf(harness.panel), 80, 'settles at the candidate');
  assert.match(harness.panel.className, /rah-static/);
  assert.match(harness.panel.className, /rah-static--height-specific/);
  assert.deepEqual(harness.log.end, [80]);

  harness.destroy();
});

test('rejecting the candidate animates back to the controlled height', async () => {
  const harness = new Harness({ initialHeight: 120, accept: false });
  harness.setNaturalHeight(300);

  harness.pointerDown({ clientY: 200 });
  harness.pointerMove({ clientY: 260 });
  assert.equal(preview(harness), 180);

  harness.pointerUp({ clientY: 260 });
  assert.deepEqual(harness.log.dragEnd, [180]);

  // The restoration targets the controlled height and starts from the preview,
  // never from the old target (no 170/180 flash).
  await settle(5);
  assert.deepEqual(harness.log.start, [120], 'restore animates to the controlled value');
  assert.equal(preview(harness), 120, 'restore starts at the controlled height');
  assert.equal(heightOf(harness.panel), 120, 'restore transition started from preview');
  assert.match(harness.panel.className, /rah-animating/);

  await settle(duration + 30);
  assert.equal(heightOf(harness.panel), 120);
  assert.match(harness.panel.className, /rah-static/);
  assert.deepEqual(harness.log.end, [120]);

  harness.destroy();
});

test('ResizeObserver shrinks an out-of-range preview without waiting for a pointer move', async () => {
  const harness = new Harness({ initialHeight: 0, accept: true });
  harness.setNaturalHeight(400);

  harness.pointerDown({ clientY: 100 });
  harness.pointerMove({ clientY: 400 });
  assert.equal(preview(harness), 300);

  // Content shrinks and the browser delivers the observer callback while the
  // pointer is still.
  harness.setNaturalHeight(200);
  harness.triggerResize();
  assert.equal(preview(harness), 200, 'preview shrank on the observer callback');

  // Growth must still not expand the preview on its own.
  harness.setNaturalHeight(350);
  harness.triggerResize();
  assert.equal(preview(harness), 200);

  // The next pointer move clamps to the fresh natural height.
  harness.pointerMove({ clientY: 400 });
  assert.equal(preview(harness), 300);

  harness.pointerUp({ clientY: 400 });
  assert.deepEqual(harness.log.dragEnd, [300]);

  harness.destroy();
});

test('an external collapse during a drag wins and drops the late pointerup', async () => {
  const harness = new Harness({ initialHeight: 200, accept: true });
  harness.setNaturalHeight(300);

  harness.pointerDown({ clientY: 100 });
  harness.pointerMove({ clientY: 170 });
  assert.equal(preview(harness), 270);

  harness.collapseFromPage();
  assert.equal(harness.heightRef.current, 0, 'page collapsed the panel');
  assert.equal(isPreviewing(harness), false, 'preview terminated immediately');
  assert.deepEqual(harness.log.dragEnd, [], 'no commit');

  // The late release must not submit anything.
  harness.pointerUp({ clientY: 170 });
  assert.deepEqual(harness.log.dragEnd, []);

  assert.deepEqual(harness.log.start, [0], 'page request is animated to');
  await settle(duration + 30);
  assert.equal(heightOf(harness.panel), 0);
  assert.match(harness.panel.className, /rah-static--height-zero/);

  harness.destroy();
});

test('content getting shorter shrinks an out-of-range preview, growth does not fill it', async () => {
  const harness = new Harness({ initialHeight: 0, accept: true });
  harness.setNaturalHeight(400);

  harness.pointerDown({ clientY: 100 });
  harness.pointerMove({ clientY: 400 });
  assert.equal(preview(harness), 300);

  // Content shrinks below the preview: only the out-of-range preview shrinks.
  harness.setNaturalHeight(150);
  harness.pointerMove({ clientY: 400 });
  assert.equal(preview(harness), 150);

  // Continue dragging within the new range.
  harness.pointerMove({ clientY: 180 });
  assert.equal(preview(harness), 80);

  // Content grows again: the preview must not jump to the new maximum...
  harness.setNaturalHeight(320);
  harness.pointerMove({ clientY: 180 });
  assert.equal(preview(harness), 80);

  // ...but further movement can still adjust it.
  harness.pointerMove({ clientY: 380 });
  assert.equal(preview(harness), 280);

  harness.pointerUp({ clientY: 380 });
  assert.deepEqual(harness.log.dragEnd, [280]);

  harness.destroy();
});

test('shrinking is also handled when ResizeObserver is not available', async () => {
  const savedResizeObserver = env.window.ResizeObserver;
  const savedGlobalResizeObserver = globalThis.ResizeObserver;

  // Remove the observer before mounting so no observer is created.
  delete env.window.ResizeObserver;
  delete globalThis.ResizeObserver;

  let harness;

  try {
    harness = new Harness({ initialHeight: 0, accept: true });
    harness.setNaturalHeight(400);

    harness.pointerDown({ clientY: 100 });
    harness.pointerMove({ clientY: 500 });
    assert.equal(preview(harness), 400, 'clamped to natural content');

    harness.setNaturalHeight(200);
    // Re-measured on every pointer move.
    harness.pointerMove({ clientY: 500 });
    assert.equal(preview(harness), 200);

    harness.pointerMove({ clientY: 250 });
    assert.equal(preview(harness), 150);

    harness.pointerUp({ clientY: 250 });
    assert.deepEqual(harness.log.dragEnd, [150]);
  } finally {
    if (harness) {
      harness.destroy();
    }
    env.window.ResizeObserver = savedResizeObserver;
    globalThis.ResizeObserver = savedGlobalResizeObserver;
  }
});

test('Escape cancels the preview without committing and restores the controlled height', async () => {
  const harness = new Harness({ initialHeight: 100 });
  harness.setNaturalHeight(300);

  harness.pointerDown({ clientY: 100 });
  harness.pointerMove({ clientY: 180 });
  assert.equal(preview(harness), 180);

  harness.keyDown('Escape');
  assert.equal(isPreviewing(harness), false);
  assert.deepEqual(harness.log.dragEnd, [], 'cancel does not commit');
  assert.deepEqual(harness.log.start, [100]);

  // Late pointerup after cancellation is ignored.
  harness.pointerUp({ clientY: 180 });
  assert.deepEqual(harness.log.dragEnd, []);

  await settle(duration + 30);
  assert.equal(heightOf(harness.panel), 100);
  assert.deepEqual(harness.log.end, [100]);

  harness.destroy();
});

test('pointercancel and lost pointer capture cancel the preview', async () => {
  for (const type of ['pointercancel', 'lostpointercapture']) {
    const harness = new Harness({ initialHeight: 100 });
    harness.setNaturalHeight(300);

    harness.pointerDown({ clientY: 100 });
    harness.pointerMove({ clientY: 190 });
    assert.equal(preview(harness), 190);

    if (type === 'pointercancel') {
      harness.pointerCancel({ clientY: 190 });
    } else {
      // A genuine capture loss: the pointer is no longer captured when the
      // browser reports the event.
      harness.releaseCapture();
      harness.fire('lostpointercapture', { clientY: 190 });
    }

    assert.equal(isPreviewing(harness), false);
    assert.deepEqual(harness.log.dragEnd, []);
    await settle(duration + 30);
    assert.equal(heightOf(harness.panel), 100);

    harness.destroy();
  }
});

test('unmounting during a drag releases capture, listeners and measurement resources', async () => {
  const harness = new Harness({ initialHeight: 100 });
  harness.setNaturalHeight(300);

  harness.pointerDown({ clientY: 100 });
  harness.pointerMove({ clientY: 190 });
  assert.equal(preview(harness), 190);
  assert.equal(env.pointerIdOf(harness.handle), 1, 'capture was taken');
  assert.ok(env.ResizeObserver.instances.size > 0, 'content is observed');

  const handle = harness.handle;
  harness.destroy();

  assert.equal(env.pointerIdOf(handle), undefined, 'capture released');
  assert.equal(env.ResizeObserver.instances.size, 0, 'ResizeObserver disconnected');

  // Late events on the detached handle must not call back or throw.
  const late = env.firePointer(handle, 'pointermove', { clientY: 400 });
  assert.equal(late.defaultPrevented, false);
  env.firePointer(handle, 'pointerup', { clientY: 400 });
  assert.deepEqual(harness.log.dragEnd, []);
  assert.deepEqual(harness.log.start, []);
});

test('a replaced handle ends the preview and the late release is ignored', async () => {
  const harness = new Harness({ initialHeight: 100 });
  harness.setNaturalHeight(300);

  harness.pointerDown({ clientY: 100 });
  harness.pointerMove({ clientY: 180 });
  assert.equal(preview(harness), 180);

  const oldHandle = harness.handle;
  harness.setHandleSlot('b');
  assert.equal(harness.handle.id, 'handle-b');
  assert.equal(isPreviewing(harness), false, 'handle swap terminates the preview');
  assert.deepEqual(harness.log.dragEnd, []);

  harness.pointerUp({ clientY: 180 });
  assert.deepEqual(harness.log.dragEnd, []);

  // Let the restore settle at the controlled height, then start a fresh
  // preview on the new handle.
  await settle(duration + 30);
  assert.equal(heightOf(harness.panel), 100);

  harness.pointerDown({ clientY: 200 });
  harness.pointerMove({ clientY: 260 });
  assert.equal(preview(harness), 160, 'fresh preview starts from the controlled height');
  harness.pointerUp({ clientY: 260 });
  assert.deepEqual(harness.log.dragEnd, [160]);

  assert.equal(env.pointerIdOf(oldHandle), undefined);

  harness.destroy();
});

test('a preview can start at 0 height even though content is display:none', async () => {
  const harness = new Harness({ initialHeight: 0, accept: true });
  harness.setNaturalHeight(300);

  // Collapsed content is hidden to keep it out of the tab order.
  assert.equal(harness.content.style.display, 'none');
  assert.equal(harness.content.offsetHeight, 0, 'hidden content reports no layout');

  harness.pointerDown({ clientY: 100 });
  assert.equal(harness.content.style.display, '', 'content is made measurable');
  assert.equal(preview(harness), 0);

  harness.pointerMove({ clientY: 160 });
  assert.equal(preview(harness), 60);
  assert.equal(harness.content.style.display, '');

  harness.pointerUp({ clientY: 160 });
  assert.deepEqual(harness.log.dragEnd, [60]);
  assert.equal(harness.content.style.display, '', 'committed content stays visible');

  await settle(duration + 30);
  assert.equal(heightOf(harness.panel), 60);
  assert.equal(harness.content.style.display, '');

  harness.destroy();
});

test('a stale hide timer from an interrupted transition cannot hide previewing content', async () => {
  const harness = new Harness({ initialHeight: 300, accept: true });
  harness.setNaturalHeight(300);

  // Start a transition to 0, but interrupt it before it completes.
  act(() => {
    harness.pageApi.setHeight(0);
  });
  assert.equal(harness.log.start.at(-1), 0, 'transition to zero started');
  setGeometry(harness.panel, { visibleHeight: 150 });

  harness.pointerDown({ clientY: 100 });
  assert.equal(preview(harness), 150, 'starts from the actual visible height');

  harness.pointerMove({ clientY: 180 });
  assert.equal(preview(harness), 230);

  // Wait past the old transition's completion time while still dragging.
  await settle(duration + 60);
  assert.equal(isPreviewing(harness), true, 'still previewing');
  assert.equal(preview(harness), 230);
  assert.equal(harness.content.style.display, '', 'content is not hidden');
  assert.equal(
    harness.log.end.filter((height) => height === 0).length,
    0,
    'the interrupted transition never reported completion into the preview',
  );

  harness.pointerUp({ clientY: 180 });
  assert.deepEqual(harness.log.dragEnd, [230]);

  harness.destroy();
});

test('an in-flight transition is taken over without a jump', async () => {
  const harness = new Harness({ initialHeight: 0, accept: true });
  harness.setNaturalHeight(400);

  // Kick off a transition to 300 and simulate the browser being mid-way
  // through painting it (inline height is already the target).
  act(() => {
    harness.pageApi.setHeight(300);
  });
  assert.equal(harness.log.start.at(-1), 300, 'previous transition started');
  setGeometry(harness.panel, { visibleHeight: 120 });

  harness.pointerDown({ clientY: 100 });
  assert.equal(
    preview(harness),
    120,
    'preview holds the currently visible height instead of the target',
  );
  assert.equal(isPreviewing(harness), true);

  harness.pointerMove({ clientY: 170 });
  assert.equal(preview(harness), 190);

  harness.destroy();
});

test('StrictMode mount/cleanup does not leak duplicate listeners or measurements', async () => {
  // StrictMode runs effect setup/cleanup/setup; a drag must still work and
  // report the release exactly once.
  const harness = new Harness({ initialHeight: 0, accept: true, strict: true });
  harness.setNaturalHeight(300);

  harness.pointerDown({ clientY: 100 });
  harness.pointerMove({ clientY: 190 });
  assert.equal(preview(harness), 90);
  harness.pointerUp({ clientY: 190 });
  assert.deepEqual(harness.log.dragEnd, [90], 'reported exactly once under StrictMode');
  await settle(duration + 30);
  assert.equal(heightOf(harness.panel), 90);

  harness.destroy();
});

test('a new drag can start before the previous rejection has settled', async () => {
  const harness = new Harness({ initialHeight: 100, accept: false });
  harness.setNaturalHeight(300);

  harness.pointerDown({ clientY: 100 });
  harness.pointerMove({ clientY: 190 });
  harness.pointerUp({ clientY: 190 });
  assert.deepEqual(harness.log.dragEnd, [190]);

  // The restore from the rejected candidate is animating; grab the handle
  // again right away. The new preview starts from the painted height.
  await settle(5);
  assert.deepEqual(harness.log.start, [100], 'restore started');

  setGeometry(harness.panel, { visibleHeight: 140 });
  harness.pointerDown({ clientY: 100 });
  assert.equal(preview(harness), 140, 'new preview starts from the visible height');
  harness.pointerMove({ clientY: 160 });
  assert.equal(preview(harness), 200);

  harness.pointerUp({ clientY: 160 });
  assert.deepEqual(harness.log.dragEnd, [190, 200], 'both releases are reported');

  await settle(duration + 30);
  assert.equal(heightOf(harness.panel), 100, 'last rejected candidate restored');

  harness.destroy();
});

test('a delayed lostpointercapture from a previous drag does not cancel the new one', async () => {
  const harness = new Harness({ initialHeight: 100, accept: true });
  harness.setNaturalHeight(300);

  harness.pointerDown({ clientY: 100 });
  harness.pointerMove({ clientY: 190 });
  harness.pointerUp({ clientY: 190 });
  assert.deepEqual(harness.log.dragEnd, [190]);

  // A second drag starts before the async lostpointercapture of the first
  // release is delivered; the handle has captured the pointer again. The first
  // drag committed 190, so the second starts there.
  harness.pointerDown({ clientY: 200 });
  harness.pointerMove({ clientY: 260 });
  assert.equal(preview(harness), 250);

  harness.fire('lostpointercapture', { clientY: 260 });
  assert.equal(isPreviewing(harness), true, 'stale capture notice did not cancel');
  assert.equal(preview(harness), 250);

  harness.pointerUp({ clientY: 260 });
  assert.deepEqual(harness.log.dragEnd, [190, 250]);

  harness.destroy();
});

test('dragHandleRef is optional: without it the component keeps its old behaviour', async () => {
  function Plain() {
    return React.createElement(
      AnimateHeight,
      { id: 'plain', height: 120 },
      React.createElement('div', { id: 'plain-content' }),
    );
  }

  const plainRoot = createRoot(env.root);
  act(() => {
    plainRoot.render(React.createElement(Plain));
  });
  const plain = env.document.getElementById('plain');
  assert.equal(heightOf(plain), 120);

  // Arbitrary pointerdowns do nothing without a configured handle.
  act(() => {
    plain.dispatchEvent(new env.window.PointerEvent('pointerdown', { clientY: 10 }));
    plain.dispatchEvent(new env.window.PointerEvent('pointermove', { clientY: 100 }));
  });
  assert.equal(heightOf(plain), 120);
  assert.equal(plain.style.transition, '');

  act(() => {
    plainRoot.unmount();
  });
});

// ------------------ Runner

let passed = 0;
const failures = [];

for (const { name, fn } of tests) {
  try {
    await fn();
    passed += 1;
    console.log(`ok ${passed} - ${name}`);
  } catch (error) {
    failures.push({ name, error });
    console.error(`not ok - ${name}`);
    console.error(error.stack || error);
  }
}

uninstallGlobals();
env.destroy();

if (failures.length > 0) {
  console.error(`\n${failures.length} height-drag check(s) failed, ${passed} passed`);
  process.exit(1);
}

console.log(`\nHEIGHT_DRAG assertions passed=${passed} files=src/index.tsx`);
