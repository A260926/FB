// Browser conformance for MobileDragDrop.createScrollChainOverride.
// Driven by tools/harness.mjs with the real rig (real Chrome layout, hit
// testing, scrolling and TouchEvent; only RAF/interval scheduling is controlled).
// Three required groups: budget (per-axis budget relay), barriers (dynamic
// barriers and changing ancestor chains), lifetime (stationary page hit and
// gesture release / next gesture). Every group records >= 2 checks; nothing
// is skipped.
export default async function scrollChainBrowserTests({rig, check}) {
  const zones = () => new Set([
    ...rig.board.root.querySelectorAll('[data-zone]'),
    ...rig.board.root.querySelectorAll('[data-card]'),
    ...rig.board.root.querySelectorAll('[id]'),
  ].map(el => el.dataset.zone || el.dataset.card || el.id).filter(Boolean));

  // ------------------------------------------------------------------ budget
  await check.group('budget', async () => {
    const {inner, outer} = rig.board;

    // Vertical-only relay: inner has exactly 3px left at its bottom band; the
    // flat 16px frame budget leaves 13 for outer; the page root stays untouched.
    rig.reset('chain');
    inner.scrollTop = inner.scrollHeight - inner.clientHeight - 3;
    const beforeY = rig.snapshot();
    rig.start(rig.point(120, 10));
    rig.tick();
    const afterY = rig.snapshot();
    check(afterY.inner.y - beforeY.inner.y === 3, 'budget/y: innermost consumes its real remaining 3px');
    check(afterY.outer.y - beforeY.outer.y === 13, 'budget/y: residual 16-3=13 is relayed once to outer');
    check(afterY.page.y === 0, 'budget/y: document root is not fed a second copy of the budget');
    rig.end();
    rig.tick(2);
    check(rig.snapshot().pendingFrames === 0, 'budget/y: end notification stops the frame loop');
    check(rig.board.events.filter(e => e.type === 'drop').length === 1, 'budget/y: gesture finishes with exactly one drop');

    // Dual-axis relay in one frame, no barriers: 3px y and 5px x left in inner;
    // each axis gets its own independent 16 budget and relays the remainder.
    rig.reset('chain');
    inner.scrollTop = inner.scrollHeight - inner.clientHeight - 3;
    inner.scrollLeft = inner.scrollWidth - inner.clientWidth - 5;
    const beforeBoth = rig.snapshot();
    rig.start(rig.point(10, 10));
    rig.tick();
    const afterBoth = rig.snapshot();
    check(afterBoth.inner.y - beforeBoth.inner.y === 3 && afterBoth.outer.y - beforeBoth.outer.y === 13,
      'budget/xy: y budget relays inner+3 then outer+13');
    check(afterBoth.inner.x - beforeBoth.inner.x === 5 && afterBoth.outer.x - beforeBoth.outer.x === 11,
      'budget/xy: x budget relays inner+5 then outer+11 independently of y');
    check(afterBoth.page.x === 0 && afterBoth.page.y === 0, 'budget/xy: budget is fully consumed inside inner/outer on both axes');
    rig.end();
    rig.tick(2);
    check(rig.snapshot().pendingFrames === 0, 'budget/xy: frames released after the dual-axis gesture');
  });

  // ---------------------------------------------------------------- barriers
  await check.group('barriers', async () => {
    const {inner, outer} = rig.board;

    // Static overscroll barrier on y only: inner consumes its 3px then the
    // contain/none behaviour truncates the y residual; x keeps relaying.
    rig.reset('chain');
    inner.scrollTop = inner.scrollHeight - inner.clientHeight - 3;
    inner.scrollLeft = inner.scrollWidth - inner.clientWidth - 5;
    inner.style.overscrollBehaviorY = 'contain';
    const beforeBarrier = rig.snapshot();
    rig.start(rig.point(10, 10));
    rig.tick();
    const afterBarrier = rig.snapshot();
    check(afterBarrier.inner.y - beforeBarrier.inner.y === 3 && afterBarrier.outer.y === 0,
      'barriers/static-y: contain consumes inner own 3 then cuts the y residual');
    check(afterBarrier.inner.x - beforeBarrier.inner.x === 5 && afterBarrier.outer.x === 11,
      'barriers/static-x: the y barrier does not block the independent x relay');
    rig.end();

    // Dynamic barrier: first frame (no barrier) relays 12px to outer; switching
    // inner to overscroll-behavior-y:contain before the next frame is read from
    // live computed style and truncates the following residual.
    rig.reset('chain');
    inner.scrollTop = inner.scrollHeight - inner.clientHeight - 4;
    const dynamicPoint = rig.point(100, 40);
    rig.start(dynamicPoint);
    rig.tick();
    const outerAfterFirstFrame = outer.scrollTop;
    check(outerAfterFirstFrame === 12, 'barriers/dynamic: pre-barrier frame relays 16-4=12 to outer');
    inner.style.overscrollBehaviorY = 'contain';
    rig.move(dynamicPoint);
    rig.tick();
    check(outer.scrollTop === outerAfterFirstFrame, 'barriers/dynamic: newly installed contain stops further outer y scroll');
    check(inner.scrollTop === inner.scrollHeight - inner.clientHeight, 'barriers/dynamic: barrier node still consumes its available part and stays at max');
    rig.end();

    // Changing ancestor chain: a second real scroll list is inserted under the
    // board root. Crossing the stationary-ish touch into it makes the next
    // frame rebuild hit element + ancestor chain; the new innermost list consumes
    // its 4px and the 12px residual travels to the document root even though the
    // root is nowhere near its own edge band.
    rig.reset('chain');
    const secondList = document.createElement('div');
    secondList.dataset.zone = 'list2';
    secondList.id = 'test-chain-list';
    secondList.style.cssText = 'position:fixed;left:700px;top:120px;width:220px;height:180px;overflow:auto;border:2px solid #c0c;background:#fff;z-index:20;';
    const secondContent = document.createElement('div');
    secondContent.dataset.zone = 'list2';
    secondContent.style.cssText = 'width:216px;height:800px;';
    for (let i = 0; i < 10; i++) {
      const row = document.createElement('div');
      row.dataset.zone = 'list2';
      row.className = 'card';
      row.textContent = '第二列表 ' + i;
      row.style.cssText = 'width:200px;height:60px;margin:0 0 8px;padding:10px;border:1px solid #939;background:#fdf;';
      secondContent.appendChild(row);
    }
    secondList.appendChild(secondContent);
    rig.board.root.appendChild(secondList);
    try {
      const innerPoint = rig.point(100, 10);
      rig.start(innerPoint);
      rig.tick();
      check(inner.scrollTop === 16, 'barriers/chain: frame over the original inner list spends the full 16 budget there');

      secondList.scrollTop = secondList.scrollHeight - secondList.clientHeight - 4;
      const listBefore = secondList.scrollTop;
      const lr = secondList.getBoundingClientRect();
      const listPoint = {
        x: lr.left + secondList.clientLeft + secondList.clientWidth - 108,
        y: lr.top + secondList.clientTop + secondList.clientHeight - 10,
      };
      rig.move(listPoint);
      rig.tick();
      check(secondList.scrollTop - listBefore === 4, 'barriers/chain: crossing into another list makes it the new innermost consumer (+4)');
      check(rig.snapshot().page.y === 12, 'barriers/chain: residual 12 reaches document.scrollingElement outside its own band');
      check(inner.scrollTop === 16, 'barriers/chain: the previous list no longer receives budget after the chain rebuild');
      rig.end();
      const listDrops = rig.board.events.filter(e => e.type === 'drop');
      check(listDrops.length === 1 && listDrops[listDrops.length - 1].target === 'list2',
        'barriers/chain: release places the single drop on the newly entered list');
    } finally {
      rig.end();
      secondList.remove();
    }
  });

  // --------------------------------------------------------------- lifetime
  await check.group('lifetime', async () => {
    rig.reset('chain');
    const pagePoint = {x: 500, y: 790};

    // Stationary client touch near the viewport bottom: the document root owns
    // the band and takes exactly one 16px budget per frame.
    rig.start(pagePoint);
    rig.tick();
    check(rig.snapshot().page.y === 16, 'lifetime/page: one frame moves the document root by exactly 16');
    rig.tick(2);

    // The ghost's original grab point (30,30 inside the 260x44 palette clone)
    // must remain on the fixed client touch; only actual page scroll compensates
    // the page-space drag image.
    const ghost = document.querySelector('.dnd-poly-drag-image');
    check(ghost !== null, 'lifetime/page: the real production drag image is present');
    const ghostRect = ghost.getBoundingClientRect();
    check(Math.abs(ghostRect.left + 30 - pagePoint.x) <= 1 && Math.abs(ghostRect.top + 30 - pagePoint.y) <= 1,
      'lifetime/page: ghost grab point tracks the unchanged client touch across page scroll');

    rig.end();
    const pageDrops = rig.board.events.filter(e => e.type === 'drop');
    check(pageDrops.length === 1 && pageDrops[0].target === 'page', 'lifetime/page: stationary point drops exactly once on the page zone');
    rig.tick(2);
    check(rig.snapshot().pendingFrames === 0, 'lifetime/end: touchend removes every scroll RAF task');

    const settled = rig.snapshot();
    rig.tick(3);
    const idle = rig.snapshot();
    check(idle.page.y === settled.page.y && idle.inner.y === settled.inner.y && idle.outer.y === settled.outer.y,
      'lifetime/end: no scrolling continues after the gesture ended');

    // A second drag on the same configured hook instance must build a fresh
    // chain from the new input instead of reusing the released gesture state.
    const dropsBeforeSecond = rig.board.events.filter(e => e.type === 'drop').length;
    const nextPoint = rig.point(120, 10);
    rig.start(nextPoint);
    rig.tick();
    check(rig.board.inner.scrollTop === 16, 'lifetime/next: the next drag re-establishes the chain and spends a fresh 16 budget on inner');
    rig.end();
    rig.tick(2);
    const allDrops = rig.board.events.filter(e => e.type === 'drop');
    check(allDrops.length === dropsBeforeSecond + 1, 'lifetime/next: the second gesture places exactly one additional drop');
    const lastTarget = allDrops[allDrops.length - 1].target;
    check(zones().has(lastTarget), 'lifetime/next: the second drop target is a real board element (' + lastTarget + ')');
    check(rig.snapshot().pendingFrames === 0, 'lifetime/next: the second gesture also releases its frames');
  });
}
