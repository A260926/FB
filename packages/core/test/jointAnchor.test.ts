import {describe, expect, test} from 'vitest';

import {
  JointAnchorController,
  buildJointAnchorCandidates,
  computePosition,
  arrow,
  flip,
  inline,
  jointAnchor,
  offset,
  selectJointAnchor,
  shift,
} from '../src';
import type {JointAnchorFragment, Platform, Rect} from '../src';

// ---------------------------------------------------------------------------
// Fixed geometry helpers
// ---------------------------------------------------------------------------

const FLOATING = {width: 120, height: 40};
const ARROW_SIZE = 10;

/** A controllable deferred promise. */
function deferred<T>() {
  let resolve!: (value: T | PromiseLike<T>) => void;
  let reject!: (reason?: unknown) => void;
  const promise = new Promise<T>((res, rej) => {
    resolve = res;
    reject = rej;
  });
  return {promise, resolve, reject};
}

function tick(ms = 0) {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

/**
 * Mock platform with deterministic geometry. `referenceRect` is honored from
 * the virtual reference's `getBoundingClientRect()` (like the DOM platform),
 * so the joint middleware's rect conversion round-trips exactly in tests.
 */
function createPlatform(
  options: {
    clip?: Rect;
    floating?: {width: number; height: number};
    arrowDimensions?: {width: number; height: number};
    clientRects?: Array<Rect>;
  } = {},
): Platform & {calls: {getClippingRect: number}} {
  const {
    clip = {x: 0, y: 0, width: 800, height: 400},
    floating = FLOATING,
    arrowDimensions = {width: ARROW_SIZE, height: ARROW_SIZE},
    clientRects,
  } = options;

  const calls = {getClippingRect: 0};

  return {
    calls,
    async getElementRects({reference}: {reference: any}) {
      const rect =
        typeof (reference as any)?.getBoundingClientRect === 'function'
          ? (reference as any).getBoundingClientRect()
          : {x: 0, y: 0, width: 100, height: 100};
      return {
        reference: {
          x: rect.x,
          y: rect.y,
          width: rect.width,
          height: rect.height,
        },
        floating: {x: 0, y: 0, ...floating},
      };
    },
    async getDimensions(element: any) {
      // The arrow element is a plain marker object; the floating is the
      // object passed to computePosition with clientWidth/clientHeight.
      if (element && element.__isArrow) {
        return arrowDimensions;
      }
      return floating;
    },
    async getClippingRect() {
      calls.getClippingRect++;
      return {...clip};
    },
    async getOffsetParent() {
      // A non-element offset parent forces arrow() to fall back to the
      // floating element's client size, matching the fixed geometry.
      return {clientWidth: floating.width, clientHeight: floating.height};
    },
    async isElement() {
      return false;
    },
    async isRTL() {
      return false;
    },
    async getClientRects(reference: any) {
      if (clientRects) {
        return clientRects.map((rect) => ({
          ...rect,
          top: rect.y,
          left: rect.x,
          right: rect.x + rect.width,
          bottom: rect.y + rect.height,
        }));
      }
      return Array.from(reference?.getClientRects?.() ?? []);
    },
  } as unknown as Platform & {calls: {getClippingRect: number}};
}

const floatingEl = {clientWidth: FLOATING.width, clientHeight: FLOATING.height};
const arrowEl = {__isArrow: true};

/** Two wrapped line boxes of one cross-line fragment with a blank gap. */
const CROSS_LINE_FRAGMENT: JointAnchorFragment = {
  id: 'cross',
  rects: [
    {x: 40, y: 40, width: 200, height: 12}, // top line: 40..52
    {x: 40, y: 80, width: 200, height: 12}, // bottom line: 80..92 (gap 52..80)
  ],
};

// ---------------------------------------------------------------------------
// Pure candidate construction / clipping
// ---------------------------------------------------------------------------

describe('buildJointAnchorCandidates', () => {
  test('clips a partially visible line to the scroll-ancestor intersection', () => {
    const {candidates, hiddenFragments} = buildJointAnchorCandidates([
      {
        id: 'partial',
        rect: {x: 20, y: 185, width: 260, height: 30}, // 185..215
        clipRect: {x: 0, y: 0, width: 300, height: 200}, // clips at y=200
      },
    ]);

    expect(hiddenFragments).toEqual([]);
    expect(candidates).toHaveLength(1);
    expect(candidates[0].visibleRect).toEqual({
      x: 20,
      y: 185,
      width: 260,
      height: 15, // 200 - 185
    });
    expect(candidates[0].visibleArea).toBe(260 * 15);
  });

  test('removes fragments whose lines are completely clipped', () => {
    const {candidates, hiddenFragments} = buildJointAnchorCandidates([
      {
        id: 'visible',
        rect: {x: 10, y: 10, width: 50, height: 12},
        clipRect: {x: 0, y: 0, width: 300, height: 200},
      },
      {
        id: 'gone',
        rect: {x: 10, y: 260, width: 50, height: 12},
        clipRect: {x: 0, y: 0, width: 300, height: 200},
      },
      {id: 'empty'},
    ]);

    expect(candidates.map((c) => c.fragmentId)).toEqual(['visible']);
    expect(hiddenFragments).toEqual([
      {fragmentId: 'gone', fragmentIndex: 1, reason: 'fully-clipped'},
      {fragmentId: 'empty', fragmentIndex: 2, reason: 'no-rects'},
    ]);
  });

  test('keeps every wrapped line as its own candidate instead of the union', () => {
    const {candidates} = buildJointAnchorCandidates([CROSS_LINE_FRAGMENT]);
    expect(candidates).toHaveLength(2);
    expect(candidates[0].visibleRect).toEqual(CROSS_LINE_FRAGMENT.rects![0]);
    expect(candidates[1].visibleRect).toEqual(CROSS_LINE_FRAGMENT.rects![1]);
    // No candidate ever spans the inter-line blank gap.
    for (const candidate of candidates) {
      expect(candidate.visibleRect.height).toBe(12);
    }
  });
});

// ---------------------------------------------------------------------------
// Selection ranking / tie stability
// ---------------------------------------------------------------------------

describe('selectJointAnchor', () => {
  function candidatesFor(fragments: Array<JointAnchorFragment>, clip?: Rect) {
    return buildJointAnchorCandidates(
      fragments.map((fragment) => ({
        ...fragment,
        clipRect: clip ?? fragment.clipRect,
      })),
    ).candidates;
  }

  test('returns an explicit hidden result when no candidate is visible', () => {
    const selection = selectJointAnchor({
      candidates: [],
      placements: ['bottom'],
      floating: FLOATING,
      boundary: {x: 0, y: 0, width: 800, height: 400},
    });
    expect(selection.visible).toBe(false);
    expect(selection.fragmentId).toBeUndefined();
  });

  test('prefers arrow-feasible pairs, then minimal overflow', () => {
    // Fragment A sits flush against the bottom edge: `bottom` placement
    // overflows heavily while `top` fits. Fragment B is comfortably placed.
    const candidates = candidatesFor(
      [
        {id: 'edge', rect: {x: 20, y: 360, width: 120, height: 12}},
        {id: 'free', rect: {x: 20, y: 100, width: 120, height: 12}},
      ],
      {x: 0, y: 0, width: 800, height: 400},
    );

    const selection = selectJointAnchor({
      candidates,
      placements: ['bottom', 'top'],
      floating: FLOATING,
      arrow: {size: ARROW_SIZE},
    });

    // The edge fragment's best is `top` (overflow 0); the free fragment's
    // best is `bottom` (overflow 0). Exact tie -> earliest candidate (edge)
    // wins, and its placement must be the fitting `top`.
    expect(selection.fragmentId).toBe('edge');
    expect(selection.placement).toBe('top');
    expect(selection.referenceRect?.y).toBe(360);
  });

  test('exact ties reuse the previous fragment id', () => {
    const candidates = candidatesFor(
      [
        {id: 'a', rect: {x: 100, y: 100, width: 200, height: 12}},
        {id: 'b', rect: {x: 100, y: 200, width: 200, height: 12}},
      ],
      {x: 0, y: 0, width: 800, height: 400},
    );

    const first = selectJointAnchor({
      candidates,
      placements: ['bottom'],
      floating: FLOATING,
      arrow: {size: ARROW_SIZE},
    });
    expect(first.fragmentId).toBe('a'); // earliest on a fresh controller

    // Reordered input (document/list rebuild) with the previous fragment
    // remembered: pure order would pick `b`, stability must keep `a`.
    const reordered = candidatesFor(
      [
        {id: 'b', rect: {x: 100, y: 200, width: 200, height: 12}},
        {id: 'a', rect: {x: 100, y: 100, width: 200, height: 12}},
      ],
      {x: 0, y: 0, width: 800, height: 400},
    );

    const stable = selectJointAnchor({
      candidates: reordered,
      placements: ['bottom'],
      floating: FLOATING,
      arrow: {size: ARROW_SIZE},
      previousFragmentId: 'a',
    });
    expect(stable.fragmentId).toBe('a');
    expect(stable.placement).toBe('bottom');
  });

  test('stability tolerance keeps the previous fragment on a near-tie', () => {
    // `a` is 1px worse than `b` on overflow after a scroll shift; within a
    // 2px tolerance the previous fragment stays.
    const candidates = candidatesFor(
      [
        {id: 'a', rect: {x: 20, y: 388, width: 120, height: 12}}, // bottom edge 400
        {id: 'b', rect: {x: 20, y: 387, width: 120, height: 12}}, // bottom edge 399
      ],
      {x: 0, y: 0, width: 800, height: 400},
    );

    const strict = selectJointAnchor({
      candidates,
      placements: ['bottom'],
      floating: FLOATING,
      previousFragmentId: 'a',
      stabilityTolerance: 0,
    });
    // Bottom placement puts the floating top at the line's bottom edge:
    // fragment `a` (line bottom at 400) overflows the 400px boundary by 40px
    // (floating height 40), while `b` (line bottom at 399) overflows by 39px.
    expect(strict.fragmentId).toBe('b');

    const tolerant = selectJointAnchor({
      candidates,
      placements: ['bottom'],
      floating: FLOATING,
      previousFragmentId: 'a',
      stabilityTolerance: 2,
    });
    expect(tolerant.fragmentId).toBe('a');
  });
});

// ---------------------------------------------------------------------------
// Middleware + computePosition integration
// ---------------------------------------------------------------------------

describe('jointAnchor middleware', () => {
  test('commits the clipped visible rect and reports hidden when all gone', async () => {
    const platform = createPlatform({
      clip: {x: 0, y: 0, width: 300, height: 200},
    });
    const fragments: Array<JointAnchorFragment> = [
      {
        id: 'partial',
        rect: {x: 20, y: 185, width: 260, height: 30},
        clipRect: {x: 0, y: 0, width: 300, height: 200},
      },
      {
        id: 'gone',
        rect: {x: 20, y: 260, width: 260, height: 20},
        clipRect: {x: 0, y: 0, width: 300, height: 200},
      },
    ];

    const result = await computePosition(
      {getBoundingClientRect: () => ({x: 0, y: 0, width: 0, height: 0})},
      floatingEl,
      {
        platform,
        placement: 'bottom',
        middleware: [
          jointAnchor({
            fragments,
            placements: ['top', 'bottom'],
            arrow: {size: ARROW_SIZE},
          }),
        ],
      },
    );

    const data = result.middlewareData.jointAnchor!;
    expect(data.hidden).toBe(false);
    expect(data.committed).toBe(true);
    expect(data.fragmentId).toBe('partial');
    // The partially clipped line's visible portion is the anchor.
    expect(data.candidate?.visibleRect).toEqual({
      x: 20,
      y: 185,
      width: 260,
      height: 15,
    });
    expect(data.hiddenFragments).toEqual([
      {fragmentId: 'gone', fragmentIndex: 1, reason: 'fully-clipped'},
    ]);
    // Chosen placement is `top` (fits): coords recomputed from the visible rect.
    expect(result.placement).toBe('top');
    expect(result.x).toBe(20 + 260 / 2 - FLOATING.width / 2); // 90
    expect(result.y).toBe(185 - FLOATING.height); // 145
  });

  test('returns an explicit hidden result when every fragment is clipped away', async () => {
    const platform = createPlatform({
      clip: {x: 0, y: 0, width: 300, height: 200},
    });
    const controller = new JointAnchorController([
      {
        id: 'gone',
        rect: {x: 20, y: 260, width: 260, height: 20},
        clipRect: {x: 0, y: 0, width: 300, height: 200},
      },
    ]);

    const result = await computePosition(controller.reference, floatingEl, {
      platform,
      placement: 'bottom',
      middleware: [jointAnchor({controller, placements: ['bottom']})],
    });

    expect(result.middlewareData.jointAnchor?.hidden).toBe(true);
    expect(result.middlewareData.jointAnchor?.visible).toBe(false);
    expect(controller.getCommittedSelection()).toBeUndefined();
  });

  test('cross-line selection + full inline/offset/flip/shift/arrow stack lands the arrow on the visible line', async () => {
    const platform = createPlatform({
      clip: {x: 0, y: 0, width: 800, height: 200},
    });
    const controller = new JointAnchorController([CROSS_LINE_FRAGMENT]);

    // Records the reference rect seen on every lifecycle pass, including
    // passes restarted by downstream resets.
    const seenReferenceRects: Array<Rect> = [];
    const probe = {
      name: 'probe',
      async fn(state: any) {
        seenReferenceRects.push({...state.rects.reference});
        return {};
      },
    };
    // A one-shot reset after the positioning stack proves a later reset does
    // not restore the union bounding rect.
    const resetOnce = {
      name: 'reset-once',
      async fn(state: any) {
        if (!state.middlewareData['reset-once']) {
          return {data: {done: true}, reset: {}};
        }
        return {};
      },
    };

    const result = await computePosition(controller.reference, floatingEl, {
      platform,
      placement: 'bottom',
      middleware: [
        jointAnchor({
          controller,
          placements: ['bottom', 'top'],
          arrow: {size: ARROW_SIZE},
        }),
        // Probe immediately after the joint commit so it observes the
        // reference rect on every restarted lifecycle pass.
        probe,
        inline(),
        offset(0),
        flip(),
        shift(),
        arrow({element: arrowEl}),
        resetOnce,
      ],
    });

    const ja = result.middlewareData.jointAnchor!;
    expect(ja.committed).toBe(true);
    expect(ja.fragmentId).toBe('cross');
    const chosenLine = ja.candidate!.visibleRect;
    // The chosen anchor is one concrete 12px line box, never the 52px union.
    expect(chosenLine.height).toBe(12);
    expect(chosenLine.width).toBe(200);

    // Every lifecycle pass after the joint commit sees the same line rect.
    expect(seenReferenceRects.length).toBeGreaterThanOrEqual(2);
    for (const rect of seenReferenceRects) {
      expect(rect).toEqual(chosenLine);
    }

    // Arrow landing point: the arrow's centered projection must fall inside
    // the selected visible line box.
    const arrowData = result.middlewareData.arrow!;
    expect(arrowData.x).toBeDefined();
    const arrowCenterX = result.x + (arrowData.x as number) + ARROW_SIZE / 2;
    const arrowAimY =
      result.placement === 'bottom'
        ? chosenLine.y + chosenLine.height
        : chosenLine.y;
    expect(arrowCenterX).toBeGreaterThanOrEqual(chosenLine.x - 0.5);
    expect(arrowCenterX).toBeLessThanOrEqual(
      chosenLine.x + chosenLine.width + 0.5,
    );
    expect(arrowAimY).toBe(chosenLine.y + chosenLine.height);

    // The naive union center (y = 66) sits in the inter-line blank gap and
    // must NOT be where the arrow lands.
    const unionCenterY = 40 + (92 - 40) / 2;
    expect(unionCenterY).toBe(66); // sanity: the gap exists
    expect(Math.abs(arrowAimY - unionCenterY)).toBeGreaterThan(10);

    // Controller memory now points at this fragment for the next computation.
    expect(controller.getLastSelectedFragmentId()).toBe('cross');
  });

  test('tie stability persists across separate computePosition calls', async () => {
    const platform = createPlatform({
      clip: {x: 0, y: 0, width: 800, height: 400},
    });
    const controller = new JointAnchorController([
      {id: 'a', rect: {x: 100, y: 100, width: 200, height: 12}},
      {id: 'b', rect: {x: 100, y: 200, width: 200, height: 12}},
    ]);
    const middleware = [
      jointAnchor({
        controller,
        placements: ['bottom'],
        arrow: {size: ARROW_SIZE},
      }),
    ];

    const first = await computePosition(controller.reference, floatingEl, {
      platform,
      placement: 'bottom',
      middleware,
    });
    expect(first.middlewareData.jointAnchor!.fragmentId).toBe('a');

    // Rebuild the set in reverse document order (e.g. re-render after
    // scrolling); scores remain exact ties but memory keeps fragment `a`.
    controller.setFragments([
      {id: 'b', rect: {x: 100, y: 200, width: 200, height: 12}},
      {id: 'a', rect: {x: 100, y: 100, width: 200, height: 12}},
    ]);

    const second = await computePosition(controller.reference, floatingEl, {
      platform,
      placement: 'bottom',
      middleware,
    });
    expect(second.middlewareData.jointAnchor!.fragmentId).toBe('a');
    expect(controller.getLastSelectedFragmentId()).toBe('a');
  });
});

// ---------------------------------------------------------------------------
// Asynchronous measurement interleaving / stale generation discard
// ---------------------------------------------------------------------------

describe('async measurement generations', () => {
  test('controller.locate discards a stale measurement after a set change', async () => {
    const measureA = deferred<{rect: Rect}>();
    const controller = new JointAnchorController([
      {id: 'a', measure: () => measureA.promise},
    ]);

    const firstLocate = controller.locate({
      placements: ['bottom'],
      floating: FLOATING,
      arrow: {size: ARROW_SIZE},
    });

    // Let the locate reach the pending measurement.
    await tick();

    // Fragment set changes while platform measurement is in flight.
    controller.setFragments([
      {id: 'b', rect: {x: 10, y: 10, width: 100, height: 12}},
    ]);

    // The stale fragment A resolves with geometry that would otherwise win.
    measureA.resolve({rect: {x: 0, y: 0, width: 500, height: 12}});

    const staleResult = await firstLocate;
    expect(staleResult).toBeNull(); // discarded
    expect(controller.getCommittedSelection()).toBeUndefined();

    // A fresh locate against the newest generation selects B.
    const fresh = await controller.locate({
      placements: ['bottom'],
      floating: FLOATING,
      arrow: {size: ARROW_SIZE},
    });
    expect(fresh?.visible).toBe(true);
    expect(fresh?.fragmentId).toBe('b');
    expect(controller.getCommittedSelection()?.fragmentId).toBe('b');
  });

  test('computePosition drops stale async measurements and the next run commits the new set', async () => {
    const platform = createPlatform();
    const measureA = deferred<{rect: Rect}>();
    const controller = new JointAnchorController([
      {
        id: 'a',
        rect: {x: 0, y: 0, width: 10, height: 10},
        measure: () => measureA.promise,
      },
    ]);

    const staleRun = computePosition(controller.reference, floatingEl, {
      platform,
      placement: 'bottom',
      middleware: [jointAnchor({controller, placements: ['bottom']})],
    });

    await tick();
    controller.setFragments([
      {id: 'b', rect: {x: 50, y: 50, width: 120, height: 12}},
    ]);
    measureA.resolve({rect: {x: 0, y: 0, width: 10, height: 10}});

    const staleResult = await staleRun;
    expect(staleResult.middlewareData.jointAnchor?.stale).toBe(true);
    expect(staleResult.middlewareData.jointAnchor?.committed).toBeUndefined();
    expect(controller.getCommittedSelection()).toBeUndefined();
    expect(controller.getLastSelectedFragmentId()).toBeUndefined();

    const freshResult = await computePosition(
      controller.reference,
      floatingEl,
      {
        platform,
        placement: 'bottom',
        middleware: [jointAnchor({controller, placements: ['bottom']})],
      },
    );
    expect(freshResult.middlewareData.jointAnchor?.committed).toBe(true);
    expect(freshResult.middlewareData.jointAnchor?.fragmentId).toBe('b');
  });

  test('concurrent locates resolve to the latest generation only', async () => {
    const d1 = deferred<{rect: Rect}>();
    const d2 = deferred<{rect: Rect}>();
    const controller = new JointAnchorController([
      {id: 'old', measure: () => d1.promise},
    ]);

    const p1 = controller.locate({placements: ['bottom'], floating: FLOATING});
    await tick();

    controller.setFragments([{id: 'new', measure: () => d2.promise}]);
    const p2 = controller.locate({placements: ['bottom'], floating: FLOATING});
    await tick();

    // Resolve the newest measurement first; p2 commits `new`.
    d2.resolve({rect: {x: 10, y: 10, width: 80, height: 12}});
    const r2 = await p2;
    expect(r2?.fragmentId).toBe('new');

    // The old run resolves afterwards and must be discarded.
    d1.resolve({rect: {x: 0, y: 0, width: 400, height: 12}});
    const r1 = await p1;
    expect(r1).toBeNull();
    expect(controller.getLastSelectedFragmentId()).toBe('new');
  });
});
