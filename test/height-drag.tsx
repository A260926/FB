/* eslint-disable no-console */
// Drag-handle tests for AnimateHeight.
//
// jsdom does not lay elements out or run CSS transitions, so a small stub
// (test/layout-dom.cjs) supplies pixel heights and models the CSS height
// transition over time. That lets a test sample the visible height of an
// unfinished transition the way a browser presents it, and then verify the
// drag takes over from that exact height.
//
// The runner (test/height-drag-runner.cjs) sets up the DOM globals and then
// calls `runTests()`.

import React, { StrictMode, useState } from 'react';
import { createRoot } from 'react-dom/client';

import AnimateHeight, { Height } from '../src/index';

const ReactAct = (React as any).act as (callback: () => any) => Promise<any>;

declare const globalThis: any;

const result = { checks: 0, failures: 0 };
const failures: string[] = [];

function check(condition: boolean, message: string) {
  result.checks += 1;
  if (!condition) {
    throw new Error(message);
  }
}

function eq(actual: unknown, expected: unknown, message: string) {
  check(
    Object.is(actual, expected),
    `${message} (expected ${String(expected)}, got ${String(actual)})`,
  );
}

function near(actual: number, expected: number, message: string, epsilon = 1) {
  check(
    Math.abs(actual - expected) <= epsilon,
    `${message} (expected ${expected}, got ${actual})`,
  );
}

const delay = (ms: number): Promise<void> =>
  new Promise<void>((resolve) => setTimeout(resolve, ms));

async function act(callback: () => void | Promise<void>): Promise<void> {
  await ReactAct(async () => {
    await callback();
  });
}

async function waitFor(predicate: () => boolean, message: string, timeout = 2500) {
  const start = Date.now();
  while (Date.now() - start < timeout) {
    if (predicate()) {
      return;
    }
    await act(() => delay(5));
  }
  throw new Error(`Timed out waiting for ${message}`);
}

// ------------------ Pointer helpers

function pointerEvent(type: string, options: Record<string, any> = {}) {
  return new globalThis.window.PointerEvent(type, {
    bubbles: true,
    cancelable: true,
    pointerId: options.pointerId ?? 1,
    pointerType: options.pointerType ?? 'mouse',
    isPrimary: options.isPrimary ?? true,
    button: options.button ?? 0,
    buttons: options.buttons ?? 1,
    clientY: options.clientY ?? 0,
  });
}

function pointerDown(target: HTMLElement, options: Record<string, any> = {}) {
  target.dispatchEvent(pointerEvent('pointerdown', options));
}

function pointerMove(clientY: number, options: Record<string, any> = {}) {
  globalThis.window.dispatchEvent(pointerEvent('pointermove', { ...options, clientY }));
}

function pointerUp(clientY: number, options: Record<string, any> = {}) {
  globalThis.window.dispatchEvent(pointerEvent('pointerup', { ...options, clientY }));
}

function pressEscape() {
  globalThis.window.dispatchEvent(
    new globalThis.window.KeyboardEvent('keydown', {
      key: 'Escape',
      bubbles: true,
      cancelable: true,
    }),
  );
}

// ------------------ Harness

function createHandle(id = 'drag-handle') {
  const element = document.createElement('div');
  element.setAttribute('id', id);
  element.style.height = '20px';

  const captured = new Set<number>();
  (element as any).setPointerCapture = (pointerId: number) => {
    captured.add(pointerId);
  };
  (element as any).releasePointerCapture = (pointerId: number) => {
    captured.delete(pointerId);
  };
  (element as any).hasPointerCapture = (pointerId: number) => captured.has(pointerId);
  (element as any).__captured = captured;

  document.body.appendChild(element);
  return element;
}

const mountedRoots: Array<{ root: ReturnType<typeof createRoot>; container: HTMLElement }> = [];

async function mount(element: React.ReactElement) {
  const container = document.createElement('div');
  document.body.appendChild(container);
  const root = createRoot(container);
  mountedRoots.push({ root, container });
  await act(() => {
    root.render(element);
  });
  return { root, container };
}

async function unmount(mounted: { root: ReturnType<typeof createRoot>; container?: HTMLElement }) {
  const index = mountedRoots.findIndex((entry) => entry.root === mounted.root);

  if (index !== -1) {
    mountedRoots.splice(index, 1);
  }

  await act(() => {
    mounted.root.unmount();
  });

  if (mounted.container) {
    mounted.container.remove();
  }
}

async function cleanupMountedRoots() {
  while (mountedRoots.length > 0) {
    const entry = mountedRoots.pop()!;
    try {
      await act(() => {
        entry.root.unmount();
      });
    } catch {
      // Ignore cleanup errors and keep cleaning the rest.
    }
    entry.container.remove();
  }
}

function styleHeight(element: HTMLElement) {
  return element.style.height;
}

function isAnimating(element: HTMLElement) {
  return element.className.includes('rah-animating');
}

// ------------------ Fixture

type FixtureOptions = {
  initialHeight?: Height;
  duration?: number;
  delay?: number;
  applyCandidate?: boolean;
  handleRef?: React.RefObject<HTMLElement | null>;
  contentHeight?: number;
  animateOpacity?: boolean;
  callbacks?: { start: number; end: number };
  onHeightDragEnd?: (candidate: number) => void;
  exposed?: (api: any) => void;
};

function Fixture({
  initialHeight = 0,
  duration = 80,
  delay = 0,
  applyCandidate = true,
  handleRef,
  contentHeight = 300,
  animateOpacity = false,
  callbacks,
  onHeightDragEnd,
  exposed,
}: FixtureOptions) {
  const [height, setHeight] = useState<Height>(initialHeight);
  const [content, setContent] = useState(contentHeight);
  const [, setRenderTick] = useState(0);

  if (exposed) {
    exposed({
      height,
      setHeight,
      content,
      setContent,
      // Re-renders so a test can simulate the page swapping the ref value.
      rerender: () => setRenderTick((tick) => tick + 1),
    });
  }

  return (
    <>
      <AnimateHeight
        id="animated"
        height={height}
        duration={duration}
        delay={delay}
        animateOpacity={animateOpacity}
        dragHandleRef={handleRef}
        onHeightAnimationStart={() => {
          if (callbacks) callbacks.start += 1;
        }}
        onHeightAnimationEnd={() => {
          if (callbacks) callbacks.end += 1;
        }}
        onHeightDragEnd={(candidate) => {
          if (onHeightDragEnd) {
            onHeightDragEnd(candidate);
          }
          if (applyCandidate) {
            setHeight(candidate);
          }
        }}
      >
        <div id="content" style={{ height: `${content}px`, flexShrink: 0 }} />
      </AnimateHeight>
      <button id="collapse" onClick={() => setHeight(0)}>
        collapse
      </button>
      <button id="shrink-content" onClick={() => setContent(120)}>
        shrink
      </button>
      <button id="grow-content" onClick={() => setContent(300)}>
        grow
      </button>
    </>
  );
}

async function mountFixture(options: FixtureOptions = {}) {
  const handleRef =
    options.handleRef || (React.createRef<HTMLElement | null>() as React.RefObject<any>);
  const handle = createHandle();
  (handleRef as any).current = handle;

  const api: any = {};
  const exposed = (value: any) => Object.assign(api, value);
  const mounted = await mount(React.createElement(Fixture, { ...options, handleRef, exposed }));
  (handleRef as any).current = handle;

  return {
    ...mounted,
    handle,
    handleRef,
    api: () => api,
    outer: () => document.getElementById('animated') as HTMLElement,
    inner: () => document.getElementById('animated')!.firstElementChild as HTMLElement,
  };
}

// ------------------ Tests

async function testAcceptCandidate() {
  const fx = await mountFixture({ initialHeight: 0, duration: 80 });

  eq(styleHeight(fx.outer()), '0px', 'starts collapsed');
  eq(fx.inner().style.display, 'none', 'collapsed content is hidden');

  await act(() => {
    pointerDown(fx.handle, { clientY: 400 });
  });
  eq(styleHeight(fx.outer()), '0px', 'preview starts at the visible height');
  eq(fx.inner().style.display, '', 'content is revealed for measurement');
  eq(fx.outer().style.transition, 'none', 'preview has no transition');

  await act(() => pointerMove(520));
  eq(styleHeight(fx.outer()), '120px', 'preview follows the pointer');
  eq(fx.outer().style.transition, 'none', 'preview ignores duration');

  await act(() => pointerMove(700));
  eq(styleHeight(fx.outer()), '300px', 'preview is clamped to the natural height');
  eq(fx.outer().style.overflow, 'hidden', 'preview clips its content');

  let heightAtRelease = '';
  await act(() => {
    heightAtRelease = styleHeight(fx.outer());
    pointerUp(700);
  });

  eq(heightAtRelease, '300px', 'preview is still rendered when the pointer is released');
  eq(styleHeight(fx.outer()), '300px', 'accepted candidate is not replaced by an old target');

  await waitFor(() => !isAnimating(fx.outer()), 'commit animation end');

  eq(styleHeight(fx.outer()), '300px', 'commit settles on the accepted height');
  eq(fx.outer().className.includes('rah-static--height-specific'), true, 'commit ends static');

  await unmount(fx);
}

async function testRejectCandidate() {
  const calls: number[] = [];
  const handle = createHandle();
  const handleRef = React.createRef<any>();
  (handleRef as any).current = handle;

  const mounted = await mount(
    React.createElement(Fixture, {
      initialHeight: 0,
      duration: 80,
      applyCandidate: false,
      handleRef,
      onHeightDragEnd: (candidate: number) => calls.push(candidate),
    }),
  );

  const outer = () => document.getElementById('animated') as HTMLElement;

  await act(() => {
    pointerDown(handle, { clientY: 100 });
    pointerMove(250);
  });
  eq(styleHeight(outer()), '150px', 'preview follows pointer before rejection');

  await act(() => {
    pointerUp(250);
  });
  eq(styleHeight(outer()), '0px', 'preview is not replaced by an old target on release');

  eq(calls.length, 1, 'onHeightDragEnd is called once');
  near(calls[0], 150, 'candidate is reported in pixels');

  // The return animation starts from the already-rendered preview. The rendered
  // height goes straight to the controlled value (0px) with a transition, so
  // the visible box animates down from 150px without repainting a stale target.
  eq(outer().style.transition.includes('80ms'), true, 'return is animated');
  eq(outer().className.includes('rah-animating'), true, 'return keeps the animation classes');

  await waitFor(() => !isAnimating(outer()), 'rejection animation end');
  eq(styleHeight(outer()), '0px', 'rejection settles on the controlled height');
  eq(outer().className.includes('rah-static--height-zero'), true, 'zero static class after rejection');
  eq(
    (outer().firstElementChild as HTMLElement).style.display,
    'none',
    'collapsed content is hidden again',
  );

  await unmount(mounted);
}

async function testExternalCollapseDuringDrag() {
  const calls: number[] = [];
  const handle = createHandle();
  const handleRef = React.createRef<any>();
  (handleRef as any).current = handle;
  const api: any = {};

  const mounted = await mount(
    React.createElement(Fixture, {
      initialHeight: 200,
      duration: 80,
      handleRef,
      onHeightDragEnd: (candidate: number) => calls.push(candidate),
      exposed: (value: any) => Object.assign(api, value),
    }),
  );

  const outer = () => document.getElementById('animated') as HTMLElement;

  await act(() => {
    pointerDown(handle, { clientY: 100 });
    pointerMove(260);
  });
  // The content natural height is 300px, so the preview clamps there.
  eq(styleHeight(outer()), '300px', 'preview is active and clamped');

  // The page collapses the details area while the user is still dragging.
  await act(() => {
    api.setHeight(0);
  });

  // The parent's new value wins immediately, even though the preview was
  // already at the content's natural height.
  eq(styleHeight(outer()), '0px', 'external height change takes over immediately');
  eq(outer().style.transition.includes('80ms'), true, 'external change uses the normal transition');

  // The later release must not commit a candidate any more.
  await act(() => {
    pointerUp(260);
    pointerMove(300);
  });
  eq(calls.length, 0, 'late release does not call onHeightDragEnd');

  await waitFor(() => !isAnimating(outer()), 'external collapse animation end');
  eq(styleHeight(outer()), '0px', 'external collapse settles on zero');

  await unmount(mounted);
}

async function testShrinkingContentThenContinueDragging() {
  const handle = createHandle();
  const handleRef = React.createRef<any>();
  (handleRef as any).current = handle;
  const api: any = {};

  const mounted = await mount(
    React.createElement(Fixture, {
      initialHeight: 0,
      duration: 80,
      handleRef,
      contentHeight: 300,
      exposed: (value: any) => Object.assign(api, value),
    }),
  );

  const outer = () => document.getElementById('animated') as HTMLElement;

  await act(() => {
    pointerDown(handle, { clientY: 100 });
    pointerMove(150);
  });
  eq(styleHeight(outer()), '50px', 'preview at 50px');

  // The detail content becomes shorter than the preview while dragging, so the
  // next pointer move re-measures and shrinks the preview into range.
  await act(() => {
    api.setContent(40);
  });
  eq(fxInnerHeight(outer()), 40, 'content is now shorter');

  await act(() => pointerMove(150));
  eq(styleHeight(outer()), '40px', 'out-of-bounds preview shrinks to the new natural height');

  // Growing the content again restores the upper bound without snapping the
  // preview to it, and later pointer movement can continue adjusting.
  await act(() => {
    api.setContent(300);
  });
  eq(styleHeight(outer()), '40px', 'growing content does not auto-fill the preview');

  await act(() => pointerMove(190));
  eq(styleHeight(outer()), '90px', 'pointer movement keeps adjusting after growth');

  await act(() => pointerUp(190));
  await waitFor(() => !isAnimating(outer()), 'commit animation end');
  eq(styleHeight(outer()), '90px', 'commit uses the last preview height');

  await unmount(mounted);
}

function fxInnerHeight(outer: HTMLElement) {
  return (outer.firstElementChild as HTMLElement).offsetHeight;
}

async function testContentShrinkWithoutResizeObserver() {
  // jsdom has no ResizeObserver, so pointer moves must re-measure.
  const handle = createHandle();
  const handleRef = React.createRef<any>();
  (handleRef as any).current = handle;
  const api: any = {};

  const mounted = await mount(
    React.createElement(Fixture, {
      initialHeight: 0,
      duration: 80,
      handleRef,
      contentHeight: 300,
      exposed: (value: any) => Object.assign(api, value),
    }),
  );

  const outer = () => document.getElementById('animated') as HTMLElement;

  await act(() => {
    pointerDown(handle, { clientY: 100 });
    pointerMove(200);
  });
  eq(styleHeight(outer()), '100px', 'preview at 100px');

  await act(() => {
    api.setContent(40);
  });
  await act(() => pointerMove(300));
  eq(styleHeight(outer()), '40px', 'pointer move re-measures and clamps content');

  await act(() => pointerUp(300));
  await waitFor(() => !isAnimating(outer()), 'commit end');
  eq(styleHeight(outer()), '40px', 'commit uses the re-measured candidate');

  await unmount(mounted);
}

async function testResizeObserverShrinksPreview() {
  const observers: any[] = [];

  class FakeResizeObserver {
    callback: () => void;
    disconnected = false;
    constructor(callback: () => void) {
      this.callback = callback;
      observers.push(this);
    }
    observe() {}
    disconnect() {
      this.disconnected = true;
    }
  }

  (globalThis.window as any).ResizeObserver = FakeResizeObserver;

  try {
    const handle = createHandle();
    const handleRef = React.createRef<any>();
    (handleRef as any).current = handle;
    const api: any = {};

    const mounted = await mount(
      React.createElement(Fixture, {
        initialHeight: 0,
        duration: 80,
        handleRef,
        contentHeight: 300,
        exposed: (value: any) => Object.assign(api, value),
      }),
    );

    const outer = () => document.getElementById('animated') as HTMLElement;
    eq(observers.length >= 1, true, 'ResizeObserver is observed');

    await act(() => {
      pointerDown(handle, { clientY: 100 });
      pointerMove(200);
    });
    eq(styleHeight(outer()), '100px', 'preview active');

    await act(() => {
      api.setContent(40);
    });
    await act(() => {
      observers[observers.length - 1].callback();
    });
    eq(styleHeight(outer()), '40px', 'ResizeObserver pulls the preview into range');

    await unmount(mounted);
    eq(observers[observers.length - 1].disconnected, true, 'ResizeObserver disconnected on unmount');
  } finally {
    (globalThis.window as any).ResizeObserver = undefined;
  }
}

async function testPreviewDoesNotRunHeightCallbacks() {
  const callbacks = { start: 0, end: 0 };
  const handle = createHandle();
  const handleRef = React.createRef<any>();
  (handleRef as any).current = handle;

  const mounted = await mount(
    React.createElement(Fixture, {
      initialHeight: 100,
      duration: 80,
      handleRef,
      callbacks,
    }),
  );

  const outer = () => document.getElementById('animated') as HTMLElement;

  await act(() => {
    pointerDown(handle, { clientY: 100 });
    pointerMove(150);
    pointerMove(250);
  });

  eq(styleHeight(outer()), '250px', 'preview is active');
  eq(callbacks.start, 0, 'preview does not run onHeightAnimationStart');
  eq(callbacks.end, 0, 'preview does not run onHeightAnimationEnd');

  await act(() => pointerMove(120));
  eq(styleHeight(outer()), '120px', 'preview moved down');
  eq(callbacks.start, 0, 'preview still does not run start callback');
  eq(callbacks.end, 0, 'preview still does not run end callback');

  await unmount(mounted);
}

async function testCancelPaths() {
  const scenarios: Array<{ name: string; cancel: () => void }> = [
    { name: 'Escape', cancel: pressEscape },
    {
      name: 'pointercancel',
      cancel: () => globalThis.window.dispatchEvent(pointerEvent('pointercancel')),
    },
    {
      name: 'lostpointercapture',
      cancel: () => globalThis.window.dispatchEvent(pointerEvent('lostpointercapture')),
    },
  ];

  for (const scenario of scenarios) {
    const calls: number[] = [];
    const handle = createHandle();
    const handleRef = React.createRef<any>();
    (handleRef as any).current = handle;
    const callbacks = { start: 0, end: 0 };

    const mounted = await mount(
      React.createElement(Fixture, {
        initialHeight: 150,
        duration: 80,
        handleRef,
        callbacks,
        onHeightDragEnd: (candidate: number) => calls.push(candidate),
      }),
    );

    const outer = () => document.getElementById('animated') as HTMLElement;

    await act(() => {
      pointerDown(handle, { clientY: 100 });
      pointerMove(200);
    });
    eq(styleHeight(outer()), '250px', `${scenario.name}: preview active`);

    await act(() => {
      scenario.cancel();
      // A release after cancelling must be ignored.
      pointerUp(280);
    });

    eq(calls.length, 0, `${scenario.name}: no commit callback`);
    eq(styleHeight(outer()), '150px', `${scenario.name}: restores controlled height`);

    await waitFor(() => !isAnimating(outer()), `${scenario.name}: restore animation end`);
    eq(styleHeight(outer()), '150px', `${scenario.name}: settles on controlled height`);
    eq((handle as any).__captured.size, 0, `${scenario.name}: pointer capture released`);
    eq(callbacks.start >= 1, true, `${scenario.name}: restore uses animation callbacks`);

    await unmount(mounted);
  }
}

async function testUnmountDuringDrag() {
  const calls: number[] = [];
  const handle = createHandle();
  const handleRef = React.createRef<any>();
  (handleRef as any).current = handle;

  const mounted = await mount(
    React.createElement(Fixture, {
      initialHeight: 100,
      duration: 80,
      handleRef,
      onHeightDragEnd: (candidate: number) => calls.push(candidate),
    }),
  );

  await act(() => {
    pointerDown(handle, { clientY: 100 });
    pointerMove(260);
  });

  const outer = () => document.getElementById('animated') as HTMLElement;
  eq(styleHeight(outer()), '260px', 'preview active before unmount');

  await unmount(mounted);

  // Listeners and capture must be released, and late events must not commit.
  eq((handle as any).__captured.size, 0, 'capture released on unmount');
  pointerMove(400);
  pointerUp(400);
  await act(() => delay(5));
  eq(calls.length, 0, 'no commit callback after unmount');
}

async function testHandleReplacement() {
  const calls: number[] = [];
  const handleRef = React.createRef<any>();
  const first = createHandle('first-handle');
  const second = createHandle('second-handle');
  (handleRef as any).current = first;

  const mounted = await mount(
    React.createElement(Fixture, {
      initialHeight: 0,
      duration: 80,
      handleRef,
      onHeightDragEnd: (candidate: number) => calls.push(candidate),
    }),
  );

  const outer = () => document.getElementById('animated') as HTMLElement;

  await act(() => {
    pointerDown(first, { clientY: 100 });
    pointerMove(180);
  });
  eq(styleHeight(outer()), '80px', 'first handle previews');
  await act(() => pointerUp(180));
  eq(calls.length, 1, 'first handle commits');
  eq(calls[0], 80, 'first handle candidate');
  await waitFor(() => !isAnimating(outer()), 'first commit ended');

  // Replace the handle; the old element no longer starts a drag, the new one does.
  (handleRef as any).current = second;

  await act(() => {
    pointerDown(first, { clientY: 100 });
    pointerMove(200);
  });
  eq(styleHeight(outer()), '80px', 'replaced handle does not start a preview');
  await act(() => pointerUp(200));
  eq(calls.length, 1, 'replaced handle does not commit');

  await act(() => {
    pointerDown(second, { clientY: 100 });
    pointerMove(200);
  });
  eq(styleHeight(outer()), '180px', 'new handle previews');
  await act(() => pointerUp(200));
  eq(calls.length, 2, 'new handle commits');
  eq(calls[1], 180, 'new handle candidate');

  await unmount(mounted);
}

async function testHandleReplacedMidDrag() {
  const calls: number[] = [];
  const handleRef = React.createRef<any>();
  const first = createHandle('first-handle');
  const second = createHandle('second-handle');
  (handleRef as any).current = first;
  const api: any = {};

  const mounted = await mount(
    React.createElement(Fixture, {
      initialHeight: 100,
      duration: 80,
      handleRef,
      onHeightDragEnd: (candidate: number) => calls.push(candidate),
      exposed: (value: any) => Object.assign(api, value),
    }),
  );

  const outer = () => document.getElementById('animated') as HTMLElement;

  await act(() => {
    pointerDown(first, { clientY: 100 });
    pointerMove(260);
  });
  eq(styleHeight(outer()), '260px', 'first handle previews');

  // The page swaps the handle while the pointer is still down and re-renders.
  await act(() => {
    (handleRef as any).current = second;
    api.rerender();
  });

  eq((first as any).__captured.size, 0, 'old handle capture released');
  eq(calls.length, 0, 'handle swap during drag does not commit');
  eq(styleHeight(outer()), '100px', 'preview returns to the controlled height');

  await waitFor(() => !isAnimating(outer()), 'restore animation end');

  // The late release from the old pointer does nothing.
  await act(() => pointerUp(260));
  eq(calls.length, 0, 'late release after handle swap does not commit');

  await unmount(mounted);
}

async function testTransitionTakeover() {
  const handle = createHandle();
  const handleRef = React.createRef<any>();
  (handleRef as any).current = handle;
  const callbacks = { start: 0, end: 0 };
  const api: any = {};

  const mounted = await mount(
    React.createElement(Fixture, {
      initialHeight: 0,
      duration: 300,
      handleRef,
      contentHeight: 300,
      callbacks,
      exposed: (value: any) => Object.assign(api, value),
    }),
  );

  const outer = () => document.getElementById('animated') as HTMLElement;

  // The page starts a normal 300ms height transition and lets it run for
  // a while. The layout stub models the CSS transition, so the rendered box
  // height is between 0 and 300 at this point (the style target is 300).
  await act(() => api.setHeight(300));
  eq(styleHeight(outer()), '300px', 'target height is requested');
  eq(outer().style.transition.includes('300ms'), true, 'the target transition is running');

  await act(() => delay(120));

  let visibleMidTransition = outer().getBoundingClientRect().height;

  check(visibleMidTransition > 0, 'transition visibly progressed');
  check(visibleMidTransition < 300, 'transition is still unfinished');

  const startCallbacks = callbacks.start;
  const endCallbacks = callbacks.end;

  await act(() => {
    // Read the visible height and start the drag in the same task, like a
    // browser pointerdown, so the comparison is not skewed by elapsed time.
    visibleMidTransition = outer().getBoundingClientRect().height;
    pointerDown(handle, { clientY: 100 });
  });

  // The preview starts from the visible height, not from the 300px target,
  // so there is no jump when the drag takes over. A few pixels of drift are
  // possible because the transition keeps running between the sample and the
  // pointerdown handler.
  const previewStart = parseFloat(styleHeight(outer()));
  check(
    Math.abs(previewStart - visibleMidTransition) <= 5,
    `preview starts from the visible mid-transition height (visible ${visibleMidTransition}, preview ${previewStart})`,
  );

  // The previous tests in this file show the component would otherwise jump
  // to the rendered target (300px).
  check(previewStart < 300 - 20, 'preview does not jump to the rendered target');
  eq(outer().style.transition, 'none', 'takeover preview has no transition');
  eq(callbacks.start, startCallbacks, 'takeover does not run an old start callback');
  eq(callbacks.end, endCallbacks, 'the unfinished transition end callback did not run');

  await act(() => pointerMove(220));
  // The visible start is sampled from the DOM; clamp to the 300px content
  // ceiling.
  near(
    parseFloat(styleHeight(outer())),
    Math.min(visibleMidTransition + 120, 300),
    'preview follows the pointer from the visible height',
    1,
  );

  // Let the old completion time pass; it must not re-target the preview or
  // hide content. The preview also follows the shrinking content upper bound
  // if the content is no longer 300px tall.
  await act(() => delay(300));
  near(fxInnerHeight(outer()), 300, 'old timer does not hide content');
  near(
    parseFloat(styleHeight(outer())),
    Math.min(visibleMidTransition + 120, fxInnerHeight(outer())),
    'old completion does not override the preview',
    1,
  );

  await act(() => pointerUp(220));
  near(parseFloat(styleHeight(outer())), Math.min(visibleMidTransition + 120, 300), 'release commits the preview', 1);

  await unmount(mounted);
}

async function testStrictModeMount() {
  const calls: number[] = [];
  const handle = createHandle();
  const handleRef = React.createRef<any>();
  (handleRef as any).current = handle;

  const mounted = await mount(
    React.createElement(
      StrictMode,
      null,
      React.createElement(Fixture, {
        initialHeight: 0,
        duration: 80,
        handleRef,
        onHeightDragEnd: (candidate: number) => calls.push(candidate),
      }),
    ),
  );

  const outer = () => document.getElementById('animated') as HTMLElement;

  await act(() => {
    pointerDown(handle, { clientY: 100 });
    pointerMove(200);
  });
  eq(styleHeight(outer()), '100px', 'StrictMode remount still previews');
  await act(() => pointerUp(200));
  eq(calls.length, 1, 'StrictMode remount commits exactly once');

  await unmount(mounted);
  pointerUp(200);
  eq(calls.length, 1, 'StrictMode cleanup ignores late events');
}

async function testZeroHeightHandleAndHideTimer() {
  const handle = createHandle();
  const handleRef = React.createRef<any>();
  (handleRef as any).current = handle;
  const callbacks = { start: 0, end: 0 };

  const mounted = await mount(
    React.createElement(Fixture, {
      initialHeight: 0,
      duration: 300,
      handleRef,
      contentHeight: 300,
      callbacks,
    }),
  );

  const outer = () => document.getElementById('animated') as HTMLElement;
  const inner = () => outer().firstElementChild as HTMLElement;

  eq(styleHeight(outer()), '0px', 'starts at zero');
  eq(inner().style.display, 'none', 'content hidden at zero');

  await act(() => {
    pointerDown(handle, { clientY: 500 });
  });
  eq(styleHeight(outer()), '0px', 'preview starts at zero from an external handle');
  eq(inner().style.display, '', 'content revealed for measurement');

  await act(() => pointerMove(560));
  eq(styleHeight(outer()), '60px', 'preview grows from zero');

  // Content in the store is 0 but the DOM content is 300.
  eq(fxInnerHeight(outer()), 300, 'measurement ignores the collapsed outer box');

  await act(() => delay(320));
  eq(styleHeight(outer()), '60px', 'preview survives old timers');
  eq(inner().style.display, '', 'old hide timer does not set display none again');
  eq(callbacks.end, 0, 'no animation end callback during preview');

  await act(() => pointerUp(560));
  await waitFor(() => !isAnimating(outer()), 'commit end');
  eq(styleHeight(outer()), '60px', 'zero-height drag commits');

  await unmount(mounted);
}

async function testPendingHideTimerCancelledByDrag() {
  const handle = createHandle();
  const handleRef = React.createRef<any>();
  (handleRef as any).current = handle;

  // Start open, then ask to collapse. The hide timer fires when the collapse
  // animation ends; starting a drag must cancel it.
  const mounted = await mount(
    React.createElement(Fixture, {
      initialHeight: 300,
      duration: 200,
      handleRef,
      contentHeight: 300,
    }),
  );

  const outer = () => document.getElementById('animated') as HTMLElement;
  const inner = () => outer().firstElementChild as HTMLElement;

  // The fixture exposes collapse through an external button.
  const collapseButton = document.getElementById('collapse') as HTMLButtonElement;
  await act(() => {
    collapseButton.click();
  });
  eq(styleHeight(outer()), '0px', 'collapse target applied');

  await act(() => delay(40));

  check(outer().getBoundingClientRect().height > 0, 'collapse is still running');

  let previewStart = 0;
  let visibleAtTakeover = 0;

  await act(() => {
    visibleAtTakeover = outer().getBoundingClientRect().height;
    pointerDown(handle, { clientY: 100 });
  });

  previewStart = parseFloat(styleHeight(outer()));

  // The transition keeps running between the sample and the drag start, so
  // allow a few pixels of drift rather than an exact match.
  check(
    Math.abs(previewStart - visibleAtTakeover) <= 5,
    `preview starts from the visible collapse height (visible ${visibleAtTakeover}, preview ${previewStart})`,
  );

  await act(() => pointerMove(160));
  const expectedPreview = Math.min(previewStart + 60, 300);

  near(parseFloat(styleHeight(outer())), expectedPreview, 'drag takes over a running collapse from the visible height', 1);
  eq(inner().style.display, '', 'content restored while dragging');

  await act(() => delay(250));
  near(
    parseFloat(styleHeight(outer())),
    expectedPreview,
    'pending collapse completion did not re-target the preview',
    1,
  );
  eq(inner().style.display, '', 'pending hide timer was cancelled');

  await unmount(mounted);
}

async function testNoHandlePreservesBehavior() {
  const unrelated = createHandle('unrelated-handle');

  const mounted = await mount(
    React.createElement(AnimateHeight, { id: 'plain', height: 0 }, 'plain content'),
  );

  const outer = () => document.getElementById('plain') as HTMLElement;
  eq(styleHeight(outer()), '0px', 'no handle keeps the static height');

  await act(() => {
    pointerDown(unrelated, { clientY: 100 });
    pointerMove(200);
  });
  eq(styleHeight(outer()), '0px', 'pointerdown without dragHandleRef does nothing');

  await unmount(mounted);
}

async function testNonPrimaryPointerIgnored() {
  const calls: number[] = [];
  const handle = createHandle();
  const handleRef = React.createRef<any>();
  (handleRef as any).current = handle;

  const mounted = await mount(
    React.createElement(Fixture, {
      initialHeight: 100,
      duration: 80,
      handleRef,
      onHeightDragEnd: (candidate: number) => calls.push(candidate),
    }),
  );

  const outer = () => document.getElementById('animated') as HTMLElement;

  await act(() => {
    pointerDown(handle, { clientY: 100, isPrimary: false });
    pointerMove(200);
  });
  eq(styleHeight(outer()), '100px', 'non-primary pointer does not preview');

  await act(() => {
    pointerDown(handle, { clientY: 100, button: 2, buttons: 2 });
    pointerMove(200);
  });
  eq(styleHeight(outer()), '100px', 'secondary button does not preview');

  await act(() => {
    pointerDown(handle, { clientY: 100, pointerId: 1 });
    pointerMove(200, { pointerId: 2 });
  });
  eq(styleHeight(outer()), '100px', 'move from another pointer id is ignored');

  await act(() => pointerMove(200, { pointerId: 1 }));
  eq(styleHeight(outer()), '200px', 'primary pointer still drives the preview');

  await act(() => pointerUp(200, { pointerId: 2 }));
  eq(calls.length, 0, 'release from another pointer id does not commit');

  await act(() => pointerUp(200, { pointerId: 1 }));
  eq(calls.length, 1, 'primary pointer release commits');

  await unmount(mounted);
}

async function testPreviewIgnoresDurationAndDelay() {
  const handle = createHandle();
  const handleRef = React.createRef<any>();
  (handleRef as any).current = handle;

  const mounted = await mount(
    React.createElement(Fixture, {
      initialHeight: 0,
      duration: 300,
      delay: 150,
      animateOpacity: true,
      handleRef,
    }),
  );

  const outer = () => document.getElementById('animated') as HTMLElement;
  const inner = () => outer().firstElementChild as HTMLElement;

  await act(() => {
    pointerDown(handle, { clientY: 100 });
    pointerMove(160);
  });

  eq(styleHeight(outer()), '60px', 'preview ignores duration and delay');
  eq(outer().style.transition, 'none', 'height preview has no transition');
  eq(inner().style.transition, 'none', 'opacity preview has no transition or delay');

  await unmount(mounted);
}

const tests: Array<[string, () => Promise<void>]> = [
  ['accepts a dragged candidate height', testAcceptCandidate],
  ['rejects a candidate and returns to the controlled height', testRejectCandidate],
  ['external collapse takes over during a drag', testExternalCollapseDuringDrag],
  ['shrinking content clamps the preview and dragging continues', testShrinkingContentThenContinueDragging],
  ['content shrink is re-measured without ResizeObserver', testContentShrinkWithoutResizeObserver],
  ['ResizeObserver pulls an out-of-range preview back', testResizeObserverShrinksPreview],
  ['preview does not run height animation callbacks', testPreviewDoesNotRunHeightCallbacks],
  ['Escape / pointercancel / lost capture cancel the preview', testCancelPaths],
  ['unmount releases the pointer and ignores late events', testUnmountDuringDrag],
  ['replacing the handle releases the old handle', testHandleReplacement],
  ['replacing the handle mid-drag cancels and releases the preview', testHandleReplacedMidDrag],
  ['an unfinished height transition is taken over by a drag', testTransitionTakeover],
  ['StrictMode remount commits once and cleans up', testStrictModeMount],
  ['zero height external handle and stale hide timers', testZeroHeightHandleAndHideTimer],
  ['pending hide timer is cancelled by a drag', testPendingHideTimerCancelledByDrag],
  ['no dragHandleRef preserves the existing behavior', testNoHandlePreservesBehavior],
  ['only the primary pointer main button drags', testNonPrimaryPointerIgnored],
  ['preview ignores duration and delay', testPreviewIgnoresDurationAndDelay],
];

export async function runTests() {
  for (const [name, test] of tests) {
    try {
      await test();
    } catch (error) {
      result.failures += 1;
      failures.push(`${name}: ${(error as Error).message}`);
    } finally {
      // Every test shares the document, so a failed test must not leak its
      // mounted tree (or a live drag session) into the next one.
      await cleanupMountedRoots();
    }
  }

  if (result.failures > 0) {
    console.error(`\nHeight drag tests: ${result.checks} assertions, ${result.failures} failed`);
    for (const failure of failures) {
      console.error(`  FAIL ${failure}`);
    }
    throw new Error(`${result.failures} height drag test(s) failed`);
  }

  console.log(`HEIGHT_DRAG assertions=${result.checks} tests=${tests.length} failures=0`);
}
