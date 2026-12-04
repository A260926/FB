/**
 * layout-history-spec.ts
 *
 * Tests for the optional element-preserving layout history added to GridStack:
 *   const history = grid.enableHistory();
 *   history.run(fn) / history.undo() / history.redo() / history.canUndo / history.canRedo
 *
 * Coverage required by the task:
 *  - one real mouse drag records exactly one step including collision-pushed panels;
 *  - a cross sub-grid round trip (root <-> existing sub grids) with ownership changes;
 *  - live controls inside panels (input value + listeners) survive replay;
 *  - an independently placed blocker makes undo fail atomically and the same step
 *    retries successfully after the blocker is moved away;
 *  - resize gestures are also one step; no-op gestures do not record;
 *  - run() composes update / removeWidget(el, false) / DOM reparent / makeWidget
 *    into a single step; plain programmatic calls are not recorded.
 *
 * The jsdom harness follows the same pointer/rect conventions as
 * spec/gridstack-spec.ts and spec/regression-spec.ts.
 */
import { GridStack, GridItemHTMLElement, GridStackNode } from '../src/gridstack';
import { LayoutHistory } from '../src/layout-history';
import { DDManager } from '../src/dd-manager';

/* -------------------------------------------------------------------------- */
/* helpers                                                                    */
/* -------------------------------------------------------------------------- */

function box(left: number, top: number, width: number, height: number): DOMRect {
  return {
    x: left, y: top, left, top, right: left + width, bottom: top + height, width, height,
    toJSON: () => ({}),
  } as DOMRect;
}

function inside(b: DOMRect | undefined, x: number, y: number): boolean {
  return !!b && x >= b.left && x <= b.right && y >= b.top && y <= b.bottom;
}

function mouse(type: string, x: number, y: number, target: EventTarget = document): void {
  target.dispatchEvent(new MouseEvent(type, { bubbles: true, cancelable: true, button: 0, clientX: x, clientY: y }));
}

function allNodes(root: GridStack): GridStackNode[] {
  const out: GridStackNode[] = [];
  const walk = (g: GridStack): void => {
    out.push(...g.engine.nodes);
    g.engine.nodes.forEach(n => { if (n.subGrid) walk(n.subGrid); });
  };
  walk(root);
  return out;
}

function nodeById(root: GridStack, id: string): GridStackNode {
  const n = allNodes(root).find(n => n.id === id);
  if (!n) throw new Error(`node ${id} not found`);
  return n;
}

function stepIds(history: LayoutHistory, which: 'past' | 'future' = 'past'): string[] {
  const stack = history as unknown as { _past: Array<{ changes: Array<{ el: GridItemHTMLElement }> }>; _future: Array<{ changes: Array<{ el: GridItemHTMLElement }> }> };
  const entry = which === 'past' ? stack._past[stack._past.length - 1] : stack._future[0];
  if (!entry) return [];
  return entry.changes
    .map(c => c.el.getAttribute('gs-id') || c.el.dataset.hid || c.el.id || '?')
    .sort();
}

function stepChangeElements(history: LayoutHistory): GridItemHTMLElement[] {
  const stack = history as unknown as { _past: Array<{ changes: Array<{ el: GridItemHTMLElement }> }> };
  const entry = stack._past[stack._past.length - 1];
  return entry ? entry.changes.map(c => c.el) : [];
}

interface TwoSubGrids {
  container: HTMLDivElement;
  root: GridStack;
  history: LayoutHistory;
  sub1: GridStack;
  sub2: GridStack;
  host1El: GridItemHTMLElement;
  host2El: GridItemHTMLElement;
  pEl: GridItemHTMLElement;
  qEl: GridItemHTMLElement;
  rEl: GridItemHTMLElement;
  input: HTMLInputElement;
  inputSpy: ReturnType<typeof vi.fn>;
}

/**
 * Build the fixed tree used by the cross-sub-grid tests:
 *   root (12 cols, cell 40, margin 0, top mode)
 *     host1 (0,0,6x10) -> sub1 (4 cols) : p (0,0,2x1) with a live input, q (2,0,2x1)
 *     host2 (6,0,6x10) -> sub2 (4 cols) : r (0,0,4x1)
 */
function buildTwoSubGrids(): TwoSubGrids {
  const container = document.createElement('div');
  container.id = 'hist-two-sub';
  document.body.appendChild(container);

  const root = GridStack.init({
    column: 12,
    cellHeight: 40,
    margin: 0,
    mode: 'top',
    animate: false,
    acceptWidgets: true,
    children: [
      {
        id: 'host1', x: 0, y: 0, w: 6, h: 10,
        subGridOpts: {
          id: 'sub1', column: 4, cellHeight: 40, margin: 0, mode: 'top', animate: false, acceptWidgets: true,
          children: [
            { id: 'p', x: 0, y: 0, w: 2, h: 1 },
            { id: 'q', x: 2, y: 0, w: 2, h: 1 },
          ],
        },
      },
      {
        id: 'host2', x: 6, y: 0, w: 6, h: 10,
        subGridOpts: {
          id: 'sub2', column: 4, cellHeight: 40, margin: 0, mode: 'top', animate: false, acceptWidgets: true,
          children: [
            { id: 'r', x: 0, y: 0, w: 4, h: 1 },
          ],
        },
      },
    ],
  }, container)!;

  const history = root.enableHistory();
  const host1 = nodeById(root, 'host1');
  const host2 = nodeById(root, 'host2');
  const sub1 = host1.subGrid!;
  const sub2 = host2.subGrid!;
  const pNode = sub1.engine.nodes.find(n => n.id === 'p')!;
  const qNode = sub1.engine.nodes.find(n => n.id === 'q')!;
  const rNode = sub2.engine.nodes.find(n => n.id === 'r')!;
  const pEl = pNode.el!;
  const qEl = qNode.el!;
  const rEl = rNode.el!;
  pEl.dataset.hid = 'p';
  qEl.dataset.hid = 'q';
  rEl.dataset.hid = 'r';

  // A real, app-owned control with state and a listener inside the moving panel.
  const content = pEl.querySelector('.grid-stack-item-content') as HTMLElement;
  const input = document.createElement('input');
  input.type = 'text';
  input.className = 'probe-input';
  input.value = 'keep-me-42';
  const inputSpy = vi.fn();
  input.addEventListener('input', inputSpy);
  content.appendChild(input);

  return {
    container, root, history, sub1, sub2,
    host1El: host1.el!, host2El: host2.el!,
    pEl, qEl, rEl, input, inputSpy,
  };
}

/* -------------------------------------------------------------------------- */
/* API + run() semantics                                                       */
/* -------------------------------------------------------------------------- */

describe('layout history > enableHistory / run() / stacks', () => {
  let container: HTMLDivElement;
  let root: GridStack;
  let aEl: GridItemHTMLElement;
  let bEl: GridItemHTMLElement;

  beforeEach(() => {
    container = document.createElement('div');
    document.body.appendChild(container);
    root = GridStack.init({ column: 12, cellHeight: 40, margin: 0, mode: 'top', animate: false }, container)!;
    aEl = root.addWidget({ id: 'a', x: 0, y: 0, w: 2, h: 1 })!;
    bEl = root.addWidget({ id: 'b', x: 2, y: 0, w: 2, h: 1 })!;
  });

  afterEach(() => {
    vi.restoreAllMocks();
    document.dispatchEvent(new MouseEvent('mouseup', { bubbles: true }));
    DDManager.dragElement = undefined;
    DDManager.dropElement = undefined;
    DDManager.resizeElement = undefined;
    container.remove();
    document.body.innerHTML = '';
  });

  it('enableHistory() returns the shared history with the required API and empty stacks', () => {
    const h = root.enableHistory();
    expect(h).toBeInstanceOf(LayoutHistory);
    expect(root.history).toBe(h);
    expect(typeof h.run).toBe('function');
    expect(typeof h.undo).toBe('function');
    expect(typeof h.redo).toBe('function');
    expect(h.canUndo).toBe(false);
    expect(h.canRedo).toBe(false);
    // calling enableHistory again returns the same instance
    expect(root.enableHistory()).toBe(h);
  });

  it('does not record programmatic update() calls outside run(), but batches run() into one step', () => {
    const h = root.enableHistory();
    // float mode keeps an explicitly requested y position (top gravity would pack it back up)
    root.mode('float');
    const changes: Array<{ reason: string; canUndo: boolean; canRedo: boolean }> = [];
    root.el.addEventListener('historychange', (e) => changes.push((e as CustomEvent).detail));

    // Independent programmatic placement (no run) -> no history.
    root.update(aEl, { x: 6 }); // free slot, no collision with b at x=2..4
    expect(nodeById(root, 'a').x).toBe(6);
    expect(h.canUndo).toBe(false);

    // run() composes two synchronous updates into a single step.
    const result = h.run(() => {
      root.update(aEl, { x: 0 }); // back beside b (touching, no overlap)
      root.update(bEl, { y: 2 });
      // Replay is refused while the run transaction is open.
      expect(h.undo()).toBe(false);
      expect(h.redo()).toBe(false);
      return 'done';
    });
    expect(result).toBe('done');
    expect(h.canUndo).toBe(true);
    expect(h.canRedo).toBe(false);
    expect(stepIds(h)).toEqual(['a', 'b']);
    // Committing a new step does not emit historychange (only successful replay does).
    expect(changes).toHaveLength(0);

    // One undo restores BOTH panels together.
    expect(h.undo()).toBe(true);
    expect(nodeById(root, 'a')).toMatchObject({ x: 6, y: 0 });
    expect(nodeById(root, 'b')).toMatchObject({ x: 2, y: 0 });
    expect(h.canUndo).toBe(false);
    expect(h.canRedo).toBe(true);
    expect(changes).toEqual([{ reason: 'undo', canUndo: false, canRedo: true }]);

    // Redo replays the composed step.
    expect(h.redo()).toBe(true);
    expect(nodeById(root, 'a')).toMatchObject({ x: 0, y: 0 });
    expect(nodeById(root, 'b')).toMatchObject({ x: 2, y: 2 });
    expect(h.canUndo).toBe(true);
    expect(h.canRedo).toBe(false);
    expect(changes[1]).toEqual({ reason: 'redo', canUndo: true, canRedo: false });
  });

  it('a no-op run creates no step and does not clear the redo branch', () => {
    const h = root.enableHistory();
    h.run(() => root.update(aEl, { x: 4 }));
    expect(h.canUndo).toBe(true);
    expect(h.undo()).toBe(true);
    expect(h.canRedo).toBe(true);

    // Same values -> net zero change.
    h.run(() => root.update(aEl, { x: 0, y: 0, w: 2, h: 1 }));
    expect(h.canUndo).toBe(false); // the only past step was undone...
    expect(h.canRedo).toBe(true);  // ...and the redo entry survived the no-op run

    expect(h.redo()).toBe(true);
    expect(nodeById(root, 'a').x).toBe(4);
  });

  it('a new valid operation after undo clears redo', () => {
    const h = root.enableHistory();
    h.run(() => root.update(aEl, { x: 4 }));
    h.undo();
    expect(h.canRedo).toBe(true);

    h.run(() => root.update(aEl, { x: 8 })); // a different valid step
    expect(h.canRedo).toBe(false);
    expect(h.canUndo).toBe(true);
    expect(stepIds(h)).toEqual(['a']);

    expect(h.undo()).toBe(true);
    expect(nodeById(root, 'a').x).toBe(0); // back to the original layout, not the x=4 step
  });
});

/* -------------------------------------------------------------------------- */
/* Cross sub-grid transfer + control preservation + validation                 */
/* -------------------------------------------------------------------------- */

describe('layout history > cross sub-grid round trip', () => {
  let tree: TwoSubGrids;

  beforeEach(() => {
    tree = buildTwoSubGrids();
  });

  afterEach(() => {
    vi.restoreAllMocks();
    document.dispatchEvent(new MouseEvent('mouseup', { bubbles: true }));
    DDManager.dragElement = undefined;
    DDManager.dropElement = undefined;
    DDManager.resizeElement = undefined;
    tree.container.remove();
    document.body.innerHTML = '';
  });

  it('records the transfer + target collision chain, replays with the same elements/controls, and stays atomic', () => {
    const { root, history: h, sub1, sub2, pEl, qEl, rEl, input, inputSpy } = tree;
    const host1El = tree.host1El;
    const host2El = tree.host2El;

    // --- jsdom has no layout: give the two host cells and the dragged panel boxes.
    const host1Box = box(0, 0, 240, 400);   // sub1 host: 6 cols * 40
    const host2Box = box(240, 0, 240, 400);  // sub2 host
    vi.spyOn(host1El, 'getBoundingClientRect').mockReturnValue(host1Box);
    vi.spyOn(host2El, 'getBoundingClientRect').mockReturnValue(host2Box);
    vi.spyOn(sub1.el, 'getBoundingClientRect').mockReturnValue(box(0, 0, 240, 400));
    vi.spyOn(sub2.el, 'getBoundingClientRect').mockReturnValue(host2Box);
    let pBox = box(0, 0, 80, 40);
    vi.spyOn(pEl, 'getBoundingClientRect').mockImplementation(() => pBox);
    vi.spyOn(sub2, 'cellWidth').mockReturnValue(60); // sub2 has 4 fixed columns in a 240px host

    (document as unknown as { elementFromPoint: (x: number, y: number) => Element }).elementFromPoint = (x, y) =>
      inside(host2Box, x, y) ? sub2.el : inside(host1Box, x, y) ? sub1.el : root.el;

    // --- Drive the real GridStack drop machinery (same path as a pointer drag).
    const dd = pEl.ddElement!.ddDraggable!;
    (dd as unknown as { helper: HTMLElement }).helper = pEl;
    DDManager.dragElement = dd;
    DDManager.dropElement = sub1.el.ddElement!.ddDroppable!;

    // gesture start on sub1 (history baseline captured here)
    const pNode = sub1.engine.nodes.find(n => n.id === 'p')!;
    sub1._onStartMoving(pEl, new MouseEvent('dragstart'), { position: { top: 0, left: 0 } } as never, pNode, 60, 40);

    // move mostly over sub2 -> dropover clones the node into sub2 and inserts it
    pBox = box(300, 100, 80, 40);
    (dd as unknown as { _checkDropTarget(e: MouseEvent): void })._checkDropTarget(
      new MouseEvent('mousemove', { clientX: 340, clientY: 120 }),
    );
    expect(DDManager.dropElement?.el).toBe(sub2.el);
    const n1 = pEl.gridstackNode!;
    expect(n1.grid).toBe(sub2);

    // settle the dragged panel onto (0,0) of sub2, colliding with r at (0,0,4x1):
    // the target collision chain pushes r down to (0,1).
    sub2._dragOrResize(
      pEl,
      { type: 'drag', target: pEl } as MouseEvent,
      { position: { left: 0, top: 0 } } as never,
      n1, 60, 40,
    );
    expect(n1).toMatchObject({ x: 0, y: 0, w: 2, h: 1 });
    expect(sub2.engine.nodes.find(n => n.id === 'r')).toMatchObject({ x: 0, y: 1, w: 4, h: 1 });

    // release over sub2 -> the real drop commit (reparent + prepare + events + history commit)
    sub2.el.ddElement!.ddDroppable!.drop(new MouseEvent('mouseup', { bubbles: true }));

    // --- Step recorded: p changed ownership sub1 -> sub2; r moved in the target chain.
    expect(h.canUndo).toBe(true);
    expect(h.canRedo).toBe(false);
    expect(stepIds(h)).toEqual(['p', 'r']);

    // Post-gesture tree consistency.
    expect(pEl.parentElement).toBe(sub2.el);
    expect(pEl.gridstackNode!.grid).toBe(sub2);
    expect(sub2.engine.nodes.map(n => n.id).sort()).toEqual(['p', 'r']);
    expect(sub1.engine.nodes.map(n => n.id)).toEqual(['q']);
    expect(sub2.el.getAttribute('gs-current-row')).toBe('2'); // r pushed to row 1 + height 1

    // --- Replay instrumentation: replay must not expose intermediate events.
    const addedSpy = vi.fn();
    const removedSpy = vi.fn();
    const changeSpy = vi.fn();
    root.on('added', addedSpy);
    root.on('removed', removedSpy);
    root.on('change', changeSpy);
    const historyEvents: Array<{ reason: string; canUndo: boolean; canRedo: boolean; atUndoParent?: string }> = [];
    root.el.addEventListener('historychange', (e) => {
      const d = (e as CustomEvent).detail;
      // Listener reads the tree AFTER every grid finished restoring.
      historyEvents.push({ ...d, atUndoParent: pEl.parentElement === sub1.el ? 'sub1' : pEl.parentElement === sub2.el ? 'sub2' : 'other' });
    });

    // --- Undo: p back to sub1 at (0,0); r back to (0,0); q untouched in sub1.
    expect(h.undo()).toBe(true);

    expect(pEl).toBe(tree.pEl); // same element reused
    expect(input).toBe(tree.input); // same control subtree
    expect(pEl.parentElement).toBe(sub1.el);
    expect(pEl.gridstackNode!.grid).toBe(sub1);
    expect(sub1.engine.nodes.map(n => n.id).sort()).toEqual(['p', 'q']);
    expect(sub2.engine.nodes.map(n => n.id)).toEqual(['r']);
    expect(nodeById(root, 'p')).toMatchObject({ x: 0, y: 0, w: 2, h: 1 });
    expect(nodeById(root, 'q')).toMatchObject({ x: 2, y: 0, w: 2, h: 1 });
    expect(nodeById(root, 'r')).toMatchObject({ x: 0, y: 0, w: 4, h: 1 });
    expect(pEl.getAttribute('gs-x')).toBe('0');
    expect(pEl.getAttribute('gs-y')).toBe('0');
    expect(sub2.el.getAttribute('gs-current-row')).toBe('1'); // emptied chain collapsed back
    expect(sub1.el.getAttribute('gs-current-row')).toBe('1');

    // Control state and its app-installed listener survived the replay.
    expect(input.value).toBe('keep-me-42');
    input.dispatchEvent(new Event('input', { bubbles: true }));
    expect(inputSpy).toHaveBeenCalledTimes(1);

    // No GridStack add/remove/change callbacks leaked the intermediate state.
    expect(addedSpy).not.toHaveBeenCalled();
    expect(removedSpy).not.toHaveBeenCalled();
    expect(changeSpy).not.toHaveBeenCalled();

    // Exactly one historychange, emitted after restore with the two availability flags.
    expect(historyEvents).toHaveLength(1);
    expect(historyEvents[0]).toMatchObject({ reason: 'undo', canUndo: false, canRedo: true, atUndoParent: 'sub1' });

    // --- Redo round trip: same element/control goes back into sub2 with the chain.
    expect(h.redo()).toBe(true);
    expect(pEl.parentElement).toBe(sub2.el);
    expect(pEl.gridstackNode!.grid).toBe(sub2);
    expect(sub2.engine.nodes.find(n => n.id === 'r')).toMatchObject({ x: 0, y: 1 });
    expect(sub2.el.getAttribute('gs-current-row')).toBe('2');
    expect(input.value).toBe('keep-me-42');
    input.dispatchEvent(new Event('input', { bubbles: true }));
    expect(inputSpy).toHaveBeenCalledTimes(2); // listener still installed after redo rebind
    expect(historyEvents).toHaveLength(2);
    expect(historyEvents[1]).toMatchObject({ reason: 'redo', canUndo: true, canRedo: false, atUndoParent: 'sub2' });
  });

  it('run() composes removeWidget(el,false) + DOM reparent + makeWidget into one transfer step', () => {
    const { root, history: h, sub1, sub2, pEl } = tree;

    const before = {
      pGrid: pEl.gridstackNode!.grid,
      pPos: { x: pEl.gridstackNode!.x, y: pEl.gridstackNode!.y },
    };
    expect(before.pGrid).toBe(sub1);

    h.run(() => {
      // Programmatic cross-grid transfer using the exact primitives called out in the task.
      sub1.removeWidget(pEl, false);          // engine node removed, DOM kept
      sub2.el.appendChild(pEl);               // DOM re-parent
      sub2.makeWidget(pEl, { x: 1, y: 1, w: 2, h: 1 }); // re-register on the target grid
    });

    expect(h.canUndo).toBe(true);
    // The step changed exactly the transferred panel element (id attribute is gone
    // because makeWidget() got a fresh options node without an id).
    expect(stepChangeElements(h)).toEqual([pEl]);
    const transferredNode = pEl.gridstackNode!;
    expect(pEl.parentElement).toBe(sub2.el);
    expect(transferredNode.grid).toBe(sub2);
    expect(transferredNode).toMatchObject({ x: 1, y: 1, w: 2, h: 1 });
    expect(sub1.engine.nodes).not.toContain(transferredNode);
    expect(sub2.engine.nodes).toContain(transferredNode);

    // One undo restores ownership + original rectangle on the SAME element/node.
    expect(h.undo()).toBe(true);
    expect(pEl.parentElement).toBe(sub1.el);
    expect(pEl.gridstackNode!).toBe(transferredNode); // node object reused by replay
    expect(transferredNode.grid).toBe(sub1);
    expect(transferredNode).toMatchObject({ x: before.pPos.x, y: before.pPos.y, w: 2, h: 1 });
    expect(sub1.engine.nodes).toContain(transferredNode);
    expect(sub2.engine.nodes).not.toContain(transferredNode);
  });

  it('refuses undo when a later independent placement blocks the restored rectangle, then retries', () => {
    const { root, history: h, sub1, sub2, pEl, rEl } = tree;
    const host1El = tree.host1El;
    const host2El = tree.host2El;
    const host1Box = box(0, 0, 240, 400);
    const host2Box = box(240, 0, 240, 400);
    vi.spyOn(host1El, 'getBoundingClientRect').mockReturnValue(host1Box);
    vi.spyOn(host2El, 'getBoundingClientRect').mockReturnValue(host2Box);
    vi.spyOn(sub1.el, 'getBoundingClientRect').mockReturnValue(box(0, 0, 240, 400));
    vi.spyOn(sub2.el, 'getBoundingClientRect').mockReturnValue(host2Box);
    let pBox = box(0, 0, 80, 40);
    vi.spyOn(pEl, 'getBoundingClientRect').mockImplementation(() => pBox);
    vi.spyOn(sub2, 'cellWidth').mockReturnValue(60);
    (document as unknown as { elementFromPoint: (x: number, y: number) => Element }).elementFromPoint = (x, y) =>
      inside(host2Box, x, y) ? sub2.el : inside(host1Box, x, y) ? sub1.el : root.el;

    const dd = pEl.ddElement!.ddDraggable!;
    (dd as unknown as { helper: HTMLElement }).helper = pEl;
    DDManager.dragElement = dd;
    DDManager.dropElement = sub1.el.ddElement!.ddDroppable!;
    const pNode = sub1.engine.nodes.find(n => n.id === 'p')!;
    sub1._onStartMoving(pEl, new MouseEvent('dragstart'), { position: { top: 0, left: 0 } } as never, pNode, 60, 40);
    pBox = box(300, 100, 80, 40);
    (dd as unknown as { _checkDropTarget(e: MouseEvent): void })._checkDropTarget(
      new MouseEvent('mousemove', { clientX: 340, clientY: 120 }),
    );
    const n1 = pEl.gridstackNode!;
    sub2._dragOrResize(pEl, { type: 'drag', target: pEl } as MouseEvent, { position: { left: 0, top: 0 } } as never, n1, 60, 40);
    sub2.el.ddElement!.ddDroppable!.drop(new MouseEvent('mouseup', { bubbles: true }));
    expect(h.canUndo).toBe(true);

    // Program (not a history step) independently moves the untouched q panel of
    // sub1 onto p's original (0,0) rectangle (q starts at (2,0)). This is a panel
    // outside the step and blocks undo.
    const qEl = tree.qEl;
    sub1.update(qEl, { x: 0, y: 0 }); // q now occupies p's before rectangle in sub1
    expect(nodeById(root, 'q')).toMatchObject({ x: 0, y: 0 });

    const notify = vi.fn();
    root.el.addEventListener('historychange', notify);

    // Undo must fail atomically: false return, stack and tree untouched, no notification.
    expect(h.undo()).toBe(false);
    expect(h.canUndo).toBe(true);
    expect(h.canRedo).toBe(false);
    expect(pEl.parentElement).toBe(sub2.el);
    expect(pEl.gridstackNode!.grid).toBe(sub2);
    expect(nodeById(root, 'p')).toMatchObject({ x: 0, y: 0 }); // still the after state
    expect(nodeById(root, 'r')).toMatchObject({ x: 0, y: 1 });
    expect(nodeById(root, 'q')).toMatchObject({ x: 0, y: 0 }); // blocker was not pushed
    expect(notify).not.toHaveBeenCalled();

    // Move the blocker back to its own slot (another independent program placement),
    // then retry the same undo.
    sub1.update(qEl, { x: 2, y: 0 });
    expect(h.undo()).toBe(true);
    expect(pEl.parentElement).toBe(sub1.el);
    expect(pEl.gridstackNode!.grid).toBe(sub1);
    expect(nodeById(root, 'p')).toMatchObject({ x: 0, y: 0 });
    expect(nodeById(root, 'r')).toMatchObject({ x: 0, y: 0 });
    expect(nodeById(root, 'q')).toMatchObject({ x: 2, y: 0 }); // unaffected panel keeps its later state
    expect(notify).toHaveBeenCalledTimes(1);
    expect(notify.mock.calls[0][0].detail).toMatchObject({ reason: 'undo', canUndo: false, canRedo: true });
  });
});

/* -------------------------------------------------------------------------- */
/* Real pointer gestures (drag collision + resize + no-op) in a single grid  */
/* -------------------------------------------------------------------------- */

describe('layout history > pointer gestures', () => {
  let container: HTMLDivElement;
  let root: GridStack;
  let rects: WeakMap<Element, DOMRect>;
  let setRect: (el: Element, r: DOMRect) => void;

  beforeEach(() => {
    container = document.createElement('div');
    document.body.appendChild(container);
    root = GridStack.init(
      { column: 12, cellHeight: 40, margin: 0, mode: 'top', animate: false },
      container,
    )!;
    vi.spyOn(root, 'cellWidth').mockReturnValue(40); // deterministic 40px cells regardless of jsdom layout

    rects = new WeakMap();
    setRect = (el, r) => rects.set(el, r);
    // Finite 1000x1000 default makes GridStack's transform probe report scale 1;
    // registered elements get explicit geometry.
    vi.spyOn(Element.prototype, 'getBoundingClientRect').mockImplementation(function (this: Element) {
      return rects.get(this) ?? box(0, 0, 1000, 1000);
    });
    (document as unknown as { elementFromPoint: (x: number, y: number) => Element }).elementFromPoint = () => root.el;
  });

  afterEach(() => {
    vi.restoreAllMocks();
    document.dispatchEvent(new MouseEvent('mouseup', { bubbles: true }));
    DDManager.dragElement = undefined;
    DDManager.dropElement = undefined;
    DDManager.resizeElement = undefined;
    delete (document as unknown as { elementFromPoint?: unknown }).elementFromPoint;
    container.remove();
    document.body.innerHTML = '';
  });

  it('one real drag is one step and records the collision-pushed panel', () => {
    const h = root.enableHistory();
    const aEl = root.addWidget({ id: 'a', x: 0, y: 0, w: 2, h: 1 })!;
    // Taller obstacle (2x2): same-size neighbours would swap instead of push.
    const bEl = root.addWidget({ id: 'b', x: 2, y: 0, w: 2, h: 2 })!;
    const aContent = aEl.querySelector('.grid-stack-item-content') as HTMLElement;

    setRect(root.el, box(0, 0, 480, 400));
    setRect(aEl, box(0, 0, 80, 40));
    setRect(bEl, box(80, 0, 80, 80));

    // Real pointer sequence: mousedown on the handle, arming move, collision move, release.
    mouse('mousedown', 5, 5, aContent);
    mouse('mousemove', 20, 20); // arms the drag and runs dragstart -> history begin
    setRect(aEl, box(80, 0, 80, 40)); // A aims at cell (2,0), the tall B's top-left
    mouse('mousemove', 120, 20);      // collision: B is pushed down to (2,1)
    mouse('mouseup', 120, 20);

    // Exactly one history step containing the dragged panel AND the pushed panel.
    expect(h.canUndo).toBe(true);
    expect(stepIds(h)).toEqual(['a', 'b']);
    expect(nodeById(root, 'a')).toMatchObject({ x: 2, y: 0, w: 2, h: 1 });
    expect(nodeById(root, 'b')).toMatchObject({ x: 2, y: 1, w: 2, h: 2 });

    // Undo restores the whole collision pair in one replay.
    expect(h.undo()).toBe(true);
    expect(nodeById(root, 'a')).toMatchObject({ x: 0, y: 0, w: 2, h: 1 });
    expect(nodeById(root, 'b')).toMatchObject({ x: 2, y: 0, w: 2, h: 2 });
    expect(h.canUndo).toBe(false);
    expect(h.canRedo).toBe(true);
    expect(bEl.getAttribute('gs-h')).toBe('2'); // tall panel attributes restored too

    // Redo replays the collision.
    expect(h.redo()).toBe(true);
    expect(nodeById(root, 'a')).toMatchObject({ x: 2, y: 0 });
    expect(nodeById(root, 'b')).toMatchObject({ x: 2, y: 1, h: 2 });
  });

  it('blocks undo on an independently placed panel and retries after it is moved', () => {
    const h = root.enableHistory();
    const aEl = root.addWidget({ id: 'a', x: 0, y: 0, w: 2, h: 1 })!;
    const bEl = root.addWidget({ id: 'b', x: 2, y: 0, w: 2, h: 2 })!; // tall -> push, not swap
    const blocker = root.addWidget({ id: 'blocker', x: 6, y: 0, w: 2, h: 1 })!;
    const aContent = aEl.querySelector('.grid-stack-item-content') as HTMLElement;

    setRect(root.el, box(0, 0, 480, 400));
    setRect(aEl, box(0, 0, 80, 40));
    setRect(bEl, box(80, 0, 80, 80));
    setRect(blocker, box(240, 0, 80, 40));

    mouse('mousedown', 5, 5, aContent);
    mouse('mousemove', 20, 20);
    setRect(aEl, box(80, 0, 80, 40)); // drag A onto B's top-left -> B pushed to (2,1)
    mouse('mousemove', 120, 20);
    mouse('mouseup', 120, 20);
    expect(stepIds(h)).toEqual(['a', 'b']);
    expect(nodeById(root, 'b')).toMatchObject({ x: 2, y: 1, h: 2 });
    expect(nodeById(root, 'blocker')).toMatchObject({ x: 6, y: 0 }); // packed back, not part of the step

    // Between user gestures the program independently places the blocker at A's old spot.
    root.update(blocker, { x: 0, y: 0 });
    expect(nodeById(root, 'blocker')).toMatchObject({ x: 0, y: 0 });

    const notify = vi.fn();
    root.el.addEventListener('historychange', notify);

    // First undo attempt is rejected: no mutation, no notification.
    expect(h.undo()).toBe(false);
    expect(h.canUndo).toBe(true);
    expect(notify).not.toHaveBeenCalled();
    expect(nodeById(root, 'a')).toMatchObject({ x: 2, y: 0 });
    expect(nodeById(root, 'b')).toMatchObject({ x: 2, y: 1 });
    expect(nodeById(root, 'blocker')).toMatchObject({ x: 0, y: 0 });

    // Move the blocker out of the restore rectangle; the same step now succeeds.
    root.update(blocker, { x: 8, y: 0 });
    expect(h.undo()).toBe(true);
    expect(nodeById(root, 'a')).toMatchObject({ x: 0, y: 0 });
    expect(nodeById(root, 'b')).toMatchObject({ x: 2, y: 0, h: 2 });
    expect(nodeById(root, 'blocker')).toMatchObject({ x: 8, y: 0 });
    expect(notify).toHaveBeenCalledTimes(1);
    expect(notify.mock.calls[0][0].detail).toEqual({ reason: 'undo', canUndo: false, canRedo: true });
  });

  it('records a resize gesture as one step and restores size on undo', () => {
    const h = root.enableHistory();
    const rEl = root.addWidget({ id: 'r', x: 0, y: 0, w: 2, h: 1 })!;
    const se = rEl.querySelector('.ui-resizable-se') as HTMLElement;
    expect(se).toBeTruthy();

    setRect(root.el, box(0, 0, 480, 400));
    setRect(rEl, box(0, 0, 80, 40)); // 2x1 cells at 40px

    // Resize the SE handle by +80px width and +40px height -> 4x2.
    mouse('mousedown', 100, 100, se);
    mouse('mousemove', 180, 140);
    mouse('mouseup', 180, 140);

    expect(h.canUndo).toBe(true);
    expect(stepIds(h)).toEqual(['r']);
    expect(nodeById(root, 'r')).toMatchObject({ x: 0, y: 0, w: 4, h: 2 });

    expect(h.undo()).toBe(true);
    expect(nodeById(root, 'r')).toMatchObject({ x: 0, y: 0, w: 2, h: 1 });
    expect(rEl.getAttribute('gs-w')).toBe('2');
    expect(rEl.getAttribute('gs-h')).toBeNull(); // h=1 is the default and omitted
    expect(h.canRedo).toBe(true);

    expect(h.redo()).toBe(true);
    expect(nodeById(root, 'r')).toMatchObject({ w: 4, h: 2 });
  });

  it('does not record a drag that ends at the original cell and does not clear redo', () => {
    const h = root.enableHistory();
    const aEl = root.addWidget({ id: 'a', x: 0, y: 0, w: 2, h: 1 })!;
    const aContent = aEl.querySelector('.grid-stack-item-content') as HTMLElement;
    setRect(root.el, box(0, 0, 480, 400));
    setRect(aEl, box(0, 0, 80, 40)); // the panel never reports a different cell

    // First build a real step and undo it so a redo branch exists.
    h.run(() => root.update(aEl, { x: 4 }));
    expect(h.undo()).toBe(true);
    expect(h.canRedo).toBe(true);
    expect(nodeById(root, 'a').x).toBe(0);

    // Start a gesture and assert replay is locked while the gesture is unfinished.
    mouse('mousedown', 5, 5, aContent);
    mouse('mousemove', 20, 20); // drag armed/started, still at cell (0,0)
    expect(h.undo()).toBe(false);
    expect(h.redo()).toBe(false); // busy gesture blocks replay even though redo has an entry

    // Further moves keep the same cell -> no layout change; release commits nothing.
    mouse('mousemove', 60, 60);
    mouse('mouseup', 60, 60);

    expect(h.canUndo).toBe(false); // the run step was already undone
    expect(h.canRedo).toBe(true);  // no-op gesture must not clear the redo branch

    expect(h.redo()).toBe(true);
    expect(nodeById(root, 'a').x).toBe(4);
  });
});
