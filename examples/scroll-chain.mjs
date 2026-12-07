// Operable scroll-chain example for the touch orchestration board.
// mount(root) renders the real board (same production polyfill, DataTransfer and
// drag event entry as the app) and switches it to the scroll-chain mode.
// run({rig, check}) drives a deterministic real-touch chain gesture through the
// harness rig and reports the actual scroll positions and drop target.
import {mountBoard} from '../app/board.mjs';

export async function mount(root) {
  const board = await mountBoard(root);
  board.setMode('chain');
  return board;
}

export async function run({rig, check}) {
  const {inner, outer} = rig.board;

  // Inner is 3px short of its bottom edge; the frame budget is 16, so the chain
  // is inner +3 then outer +13 (mirrors docs/scroll-chain.md worked example).
  rig.reset('chain');
  inner.scrollTop = inner.scrollHeight - inner.clientHeight - 3;
  const before = rig.snapshot();
  const point = rig.point(120, 10);

  rig.start(point);
  rig.tick();
  rig.end();
  rig.tick(2);

  const after = rig.snapshot();
  const drops = rig.board.events.filter(event => event.type === 'drop');
  const dropTarget = drops.length > 0 ? drops[drops.length - 1].target : null;

  check(after.inner.y - before.inner.y === 3, 'example: inner consumed exactly its remaining 3px');
  check(after.outer.y - before.outer.y === 13, 'example: outer received the 13px residual');
  check(drops.length === 1 && typeof dropTarget === 'string' && dropTarget !== '',
    'example: one real production drop landed on ' + dropTarget);
  check(rig.snapshot().pendingFrames === 0, 'example: chain frame loop released after drop');

  return {
    tag: 'SCROLL_CHAIN_EXAMPLE',
    mode: 'chain',
    params: {threshold: 60, velocity: 16},
    input: point,
    scroll: {
      inner: {x: after.inner.x, y: after.inner.y},
      outer: {x: after.outer.x, y: after.outer.y},
      page: {x: after.page.x, y: after.page.y},
    },
    dropTarget,
    events: rig.board.events.map(event => ({type: event.type, target: event.target})),
  };
}
