import {
  createSandbox,
  triggerEvent,
  clickMouse,
  moveMouse,
  releaseMouse,
  touchStart,
  touchMove,
  touchRelease,
  waitForDragDelay,
  DRAG_DELAY,
} from 'helper';

import TreeSortable from '..';

const sampleMarkup = `
  <ol class="tree" data-root>
    <li data-node id="a">
      <div data-row class="row">A</div>
      <ol data-children>
        <li data-node id="a1">
          <div data-row class="row">A1</div>
          <ol data-children>
            <li data-node id="a1x"><div data-row class="row">A1X</div></li>
          </ol>
        </li>
        <li data-node id="a2"><div data-row class="row">A2</div></li>
      </ol>
    </li>
    <li data-node id="b" data-collapsed>
      <div data-row class="row">B</div>
      <ol data-children>
        <li data-node id="b1"><div data-row class="row">B1</div></li>
      </ol>
    </li>
    <li data-node id="c"><div data-row class="row">C</div></li>
    <li data-node id="d" data-collapsed>
      <div data-row class="row">D</div>
      <ol data-children>
        <li data-node id="d1"><div data-row class="row">D1</div></li>
      </ol>
    </li>
  </ol>
`;

const ROW_HEIGHT = 30;

describe('TreeSortable', () => {
  let sandbox;
  let root;
  let treeSortable;
  let rectMap;

  let nodeA;
  let nodeA1;
  let nodeA1X;
  let nodeA2;
  let nodeB;
  let nodeB1;
  let nodeC;
  let nodeD;

  function setRect(element, top) {
    const rect = {
      top,
      bottom: top + ROW_HEIGHT,
      height: ROW_HEIGHT,
      left: 0,
      right: 100,
      width: 100,
      x: 0,
      y: top,
    };

    rectMap.set(element, rect);
    element.getBoundingClientRect = () => rect;
  }

  function layoutRows() {
    const rows = sandbox.querySelectorAll('[data-row]');

    rows.forEach((row, index) => {
      setRect(row, index * ROW_HEIGHT);
    });
  }

  function rowOf(node) {
    return node.querySelector(':scope > [data-row]');
  }

  function yAt(node, zone) {
    const rect = rectMap.get(rowOf(node));

    if (zone === 'before') {
      return rect.top + 5;
    }

    if (zone === 'after') {
      return rect.top + ROW_HEIGHT - 5;
    }

    return rect.top + ROW_HEIGHT / 2;
  }

  function hover(node, zone) {
    const y = yAt(node, zone);

    moveMouse(rowOf(node), {clientX: 10, clientY: y, pageX: 10, pageY: y});
  }

  function touchHover(node, zone) {
    const y = yAt(node, zone);

    touchMove(rowOf(node), {
      touches: [{pageX: 10, pageY: y}],
    });
  }

  function startDrag(node) {
    clickMouse(rowOf(node));
    waitForDragDelay();
  }

  function stopDrag() {
    releaseMouse(treeSortable.source);
  }

  function ids(nodes) {
    return [...nodes].map((node) => node.id);
  }

  function childrenList(node) {
    return node.querySelector(':scope > ol[data-children]');
  }

  beforeEach(() => {
    sandbox = createSandbox(sampleMarkup);
    root = sandbox.querySelector('[data-root]');

    rectMap = new Map();

    treeSortable = new TreeSortable(root, {
      delay: DRAG_DELAY,
      expandDelay: 400,
    });

    layoutRows();

    nodeA = sandbox.querySelector('#a');
    nodeA1 = sandbox.querySelector('#a1');
    nodeA1X = sandbox.querySelector('#a1x');
    nodeA2 = sandbox.querySelector('#a2');
    nodeB = sandbox.querySelector('#b');
    nodeB1 = sandbox.querySelector('#b1');
    nodeC = sandbox.querySelector('#c');
    nodeD = sandbox.querySelector('#d');
  });

  afterEach(() => {
    if (treeSortable) {
      treeSortable.destroy();
    }

    sandbox.remove();
  });

  it('re-parents a node in front of another node and preserves subtree identity', () => {
    const moves = [];
    const a1xListener = jest.fn();

    nodeA1X.addEventListener('click', a1xListener);

    treeSortable.on('tree:move', (event) => {
      moves.push({
        node: event.node,
        parent: event.parent,
        before: event.before,
      });
    });

    startDrag(nodeA1);
    hover(nodeB, 'before');
    stopDrag();

    expect(moves).toStrictEqual([
      {
        node: nodeA1,
        parent: root,
        before: nodeB,
      },
    ]);

    expect(nodeA1.parentNode).toBe(root);
    expect(nodeA1.nextElementSibling).toBe(nodeB);

    // the whole subtree travels with the node, object identity and order kept
    expect(nodeA1.contains(nodeA1X)).toBe(true);
    expect(nodeA1.querySelector('#a1x')).toBe(nodeA1X);
    expect(ids(nodeA1.querySelectorAll('[data-node]'))).toStrictEqual(['a1x']);

    nodeA1X.dispatchEvent(new Event('click'));
    expect(a1xListener).toHaveBeenCalledTimes(1);

    // untouched siblings keep their order
    expect(ids(root.querySelectorAll(':scope > [data-node]'))).toStrictEqual([
      'a',
      'a1',
      'b',
      'c',
      'd',
    ]);
  });

  it('appends a node as the last child through the middle zone, creating a child list', () => {
    const moves = [];

    treeSortable.on('tree:move', (event) => {
      moves.push({
        parent: event.parent,
        before: event.before,
      });
    });

    expect(childrenList(nodeC)).toBeNull();

    startDrag(nodeB1);
    hover(nodeC, 'middle');

    const createdList = childrenList(nodeC);

    expect(createdList).not.toBeNull();
    expect(treeSortable.source.parentNode).toBe(createdList);

    stopDrag();

    expect(moves).toHaveLength(1);
    expect(moves[0].parent).toBe(createdList);
    expect(moves[0].before).toBeNull();
    expect(nodeB1.parentNode).toBe(createdList);
    expect(createdList.children).toHaveLength(1);
    expect(createdList.firstElementChild).toBe(nodeB1);
  });

  it('rejects dropping an ancestor into one of its descendants', () => {
    const moveSpy = jest.fn();

    treeSortable.on('tree:move', moveSpy);

    startDrag(nodeA);
    hover(nodeA1, 'middle');

    expect(moveSpy).not.toHaveBeenCalled();
    expect(treeSortable.treeState.currentLegal).toBe(false);

    hover(nodeA1X, 'after');
    expect(moveSpy).not.toHaveBeenCalled();

    stopDrag();

    // whole drag is reverted, nothing was re-parented
    expect(nodeA.parentNode).toBe(root);
    expect(nodeA1.parentNode).toBe(childrenList(nodeA));
    expect(nodeA.contains(nodeA1X)).toBe(true);
    expect(ids(root.querySelectorAll(':scope > [data-node]'))).toStrictEqual([
      'a',
      'b',
      'c',
      'd',
    ]);
  });

  it('never expands a descendant even after waiting the full expand delay', () => {
    nodeA1.setAttribute('data-collapsed', '');

    startDrag(nodeA);
    hover(nodeA1, 'middle');

    expect(treeSortable.isCollapsed(nodeA1)).toBe(true);

    jest.advanceTimersByTime(500);

    expect(treeSortable.isCollapsed(nodeA1)).toBe(true);

    stopDrag();

    expect(treeSortable.isCollapsed(nodeA1)).toBe(true);
    expect(nodeA1.parentNode).toBe(childrenList(nodeA));
  });

  it('does not expand a collapsed node while hovering shorter than expandDelay', () => {
    startDrag(nodeC);
    hover(nodeB, 'middle');

    expect(treeSortable.isCollapsed(nodeB)).toBe(true);
    expect(treeSortable.treeState.currentLegal).toBe(false);

    jest.advanceTimersByTime(350);

    expect(treeSortable.isCollapsed(nodeB)).toBe(true);

    // leaving the row cancels the pending expansion
    hover(nodeC, 'after');
    jest.advanceTimersByTime(500);

    expect(treeSortable.isCollapsed(nodeB)).toBe(true);

    treeSortable.cancel();

    expect(treeSortable.isCollapsed(nodeB)).toBe(true);
  });

  it('expands a collapsed node after expandDelay and keeps it expanded when it receives the subtree', () => {
    const moveSpy = jest.fn();

    treeSortable.on('tree:move', moveSpy);

    startDrag(nodeC);
    hover(nodeB, 'middle');

    jest.advanceTimersByTime(401);

    expect(treeSortable.isCollapsed(nodeB)).toBe(false);

    // after expanding, the middle zone becomes a legal child candidate
    expect(moveSpy).toHaveBeenCalledTimes(1);
    const event = moveSpy.mock.calls[0][0];

    expect(event.parent).toBe(childrenList(nodeB));
    expect(event.before).toBeNull();

    stopDrag();

    expect(nodeC.parentNode).toBe(childrenList(nodeB));

    // B now contains the moved subtree, so it has to stay expanded
    expect(treeSortable.isCollapsed(nodeB)).toBe(false);
  });

  it('re-collapses a branch that was only opened while passing by, on commit', () => {
    startDrag(nodeC);

    // B opens automatically while hovering it
    hover(nodeB, 'middle');
    jest.advanceTimersByTime(401);
    expect(treeSortable.isCollapsed(nodeB)).toBe(false);

    // then the actual drop lands back in the root, outside B
    hover(nodeD, 'after');
    stopDrag();

    expect(nodeC.parentNode).toBe(root);
    expect(treeSortable.isCollapsed(nodeB)).toBe(true);
  });

  it('cancels the first expansion wait when switching from branch A to branch B', () => {
    startDrag(nodeC);

    nodeA.setAttribute('data-collapsed', '');
    hover(nodeA, 'middle');

    // waiting on branch A, then switching to branch B before the delay elapses
    jest.advanceTimersByTime(200);
    expect(treeSortable.isCollapsed(nodeA)).toBe(true);

    hover(nodeB, 'middle');
    jest.advanceTimersByTime(401);

    // B opens after the full delay, A's stale timer never fired
    expect(treeSortable.isCollapsed(nodeB)).toBe(false);
    expect(treeSortable.isCollapsed(nodeA)).toBe(true);

    treeSortable.cancel();

    expect(treeSortable.isCollapsed(nodeB)).toBe(true);
    expect(treeSortable.isCollapsed(nodeA)).toBe(true);
  });

  it('keeps branches expanded through setExpanded when the drag is canceled', () => {
    startDrag(nodeC);

    // the panel's own expand button toggles B while a drag is in progress
    treeSortable.setExpanded(nodeB, true);
    expect(treeSortable.isCollapsed(nodeB)).toBe(false);

    // D is only opened automatically by hovering it
    hover(nodeD, 'middle');
    jest.advanceTimersByTime(401);
    expect(treeSortable.isCollapsed(nodeD)).toBe(false);

    treeSortable.cancel();

    expect(treeSortable.isCollapsed(nodeB)).toBe(false);
    expect(treeSortable.isCollapsed(nodeD)).toBe(true);

    // original structure is fully restored
    expect(nodeC.parentNode).toBe(root);
    expect(ids(root.querySelectorAll(':scope > [data-node]'))).toStrictEqual([
      'a',
      'b',
      'c',
      'd',
    ]);
  });

  it('reverts the entire drag when released on an illegal position', () => {
    const moveSpy = jest.fn();

    treeSortable.on('tree:move', moveSpy);

    startDrag(nodeA);
    hover(nodeC, 'before');

    expect(moveSpy).toHaveBeenCalledTimes(1);
    expect(moveSpy.mock.calls[0][0].parent).toBe(root);

    // now hover an illegal descendant position; the legal preview must remain
    hover(nodeA1, 'middle');
    expect(treeSortable.treeState.currentLegal).toBe(false);
    expect(moveSpy).toHaveBeenCalledTimes(1);

    stopDrag();

    // releasing while illegal commits nothing, the whole drag is withdrawn
    expect(nodeA.parentNode).toBe(root);
    expect(ids(childrenList(nodeA).children)).toStrictEqual(['a1', 'a2']);
  });

  it('keeps the last legal preview when tree:move is canceled', () => {
    treeSortable.on('tree:move', (event) => {
      if (event.parent !== root) {
        event.cancel();
      }
    });

    startDrag(nodeA2);
    hover(nodeB, 'before');

    expect(treeSortable.treeState.currentLegal).toBe(true);
    expect(treeSortable.source.nextElementSibling).toBe(nodeB);

    // nesting into B is rejected, preview stays at the last legal spot
    hover(nodeB, 'middle');
    expect(treeSortable.treeState.currentLegal).toBe(false);
    expect(treeSortable.source.nextElementSibling).toBe(nodeB);

    stopDrag();

    // release on the rejected position withdraws the whole drag
    expect(nodeA2.parentNode).toBe(childrenList(nodeA));
  });

  it('cancels through cancel(), Escape and touchcancel without losing identity', () => {
    const descendantRefs = [nodeA1, nodeA1X, nodeA2];
    const originalOrder = ids(childrenList(nodeA).children);

    // cancel()
    startDrag(nodeA);
    hover(nodeB, 'before');
    treeSortable.cancel();

    expect(nodeA.parentNode).toBe(root);
    descendantRefs.forEach((ref) => expect(root.contains(ref)).toBe(true));
    expect(ids(childrenList(nodeA).children)).toStrictEqual(originalOrder);

    // Escape
    startDrag(nodeA);
    hover(nodeC, 'after');
    triggerEvent(document, 'keydown', {key: 'Escape'});

    expect(nodeA.parentNode).toBe(root);
    expect(ids(childrenList(nodeA).children)).toStrictEqual(originalOrder);

    // touchcancel through the real touch sensor
    touchStart(rowOf(nodeA));
    waitForDragDelay();
    touchHover(nodeB, 'before');
    triggerEvent(rowOf(nodeB), 'touchcancel', {
      touches: [{pageX: 10, pageY: yAt(nodeB, 'before')}],
    });

    expect(nodeA.parentNode).toBe(root);
    expect(ids(childrenList(nodeA).children)).toStrictEqual(originalOrder);
    expect(nodeA1).toBe(descendantRefs[0]);
    expect(nodeA1X).toBe(descendantRefs[1]);
    expect(nodeA2).toBe(descendantRefs[2]);
  });

  it('supports a second drag after cancel with per-drag event counts', () => {
    const firstMoves = jest.fn();

    treeSortable.on('tree:move', firstMoves);

    startDrag(nodeA2);
    hover(nodeC, 'before');
    expect(firstMoves).toHaveBeenCalledTimes(1);
    treeSortable.cancel();

    expect(nodeA2.parentNode).toBe(childrenList(nodeA));

    const secondMoves = jest.fn();

    treeSortable.on('tree:move', secondMoves);

    startDrag(nodeA2);
    hover(nodeC, 'after');

    // no duplicated listeners from the canceled drag
    expect(secondMoves).toHaveBeenCalledTimes(1);
    expect(firstMoves).toHaveBeenCalledTimes(2);

    stopDrag();

    expect(nodeA2.parentNode).toBe(root);
    expect(nodeA2.previousElementSibling).toBe(nodeC);
    expect(nodeA.contains(nodeA1)).toBe(true);
    expect(nodeA1.contains(nodeA1X)).toBe(true);
  });

  it('drops into an empty root list', () => {
    const singleTreeMarkup = `
      <ol data-root>
        <li data-node id="only"><div data-row class="row">Only</div></li>
      </ol>
    `;
    const singleSandbox = createSandbox(singleTreeMarkup);
    const singleRoot = singleSandbox.querySelector('[data-root]');
    const onlyNode = singleSandbox.querySelector('#only');
    const singleSortable = new TreeSortable(singleRoot, {
      delay: DRAG_DELAY,
    });

    setRect(onlyNode.querySelector('[data-row]'), 0);

    const moveSpy = jest.fn();

    singleSortable.on('tree:move', moveSpy);

    clickMouse(onlyNode.querySelector('[data-row]'));
    waitForDragDelay();
    moveMouse(singleRoot, {clientX: 5, clientY: 1, pageX: 5, pageY: 1});
    releaseMouse(singleSortable.source);

    expect(moveSpy).toHaveBeenCalledTimes(1);
    expect(moveSpy.mock.calls[0][0].parent).toBe(singleRoot);
    expect(moveSpy.mock.calls[0][0].before).toBeNull();
    expect(singleRoot.children).toHaveLength(1);
    expect(singleRoot.firstElementChild).toBe(onlyNode);

    singleSortable.destroy();
    singleSandbox.remove();
  });

  it('fires tree:move only when the candidate actually changes', () => {
    const moveSpy = jest.fn();

    treeSortable.on('tree:move', moveSpy);

    startDrag(nodeC);

    hover(nodeB, 'before');
    hover(nodeB, 'before');
    hover(nodeB, 'before');

    expect(moveSpy).toHaveBeenCalledTimes(1);

    hover(nodeB, 'after');
    expect(moveSpy).toHaveBeenCalledTimes(2);

    treeSortable.cancel();
  });

  it('can be destroyed mid drag and restores the original position', () => {
    startDrag(nodeA2);
    hover(nodeC, 'before');

    treeSortable.destroy();
    treeSortable = null;

    expect(nodeA2.parentNode).toBe(childrenList(nodeA));
    expect(nodeA2.nextElementSibling).toBeNull();
    expect(sandbox.querySelector('.tree-sortable-source--preview')).toBeNull();
  });

  it('only picks up a node from its title row', () => {
    const childList = childrenList(nodeA);

    // pressing inside the children list, outside the title row, starts nothing
    clickMouse(childList);
    waitForDragDelay();

    expect(treeSortable.isDragging()).toBe(false);
    expect(treeSortable.treeState).toBeNull();

    // pressing the title row starts the drag
    startDrag(nodeA);
    expect(treeSortable.isDragging()).toBe(true);
    treeSortable.cancel();
  });

  it('appends to the start list when the original sibling reference was removed', () => {
    const startList = childrenList(nodeA);

    startDrag(nodeA1);
    hover(nodeC, 'before');

    // at drag start A2 was the reference sibling; the application removes it
    expect(nodeA1.nextElementSibling || nodeA2).toBe(nodeA2);
    nodeA2.remove();

    treeSortable.cancel();

    // no rebuild: the original node is appended after the missing reference
    expect(nodeA1.parentNode).toBe(startList);
    expect(startList.children).toHaveLength(1);
    expect(startList.firstElementChild).toBe(nodeA1);
  });

  it('does not move content from a late expansion callback after cancel', () => {
    startDrag(nodeC);
    hover(nodeB, 'middle');

    treeSortable.cancel();

    // timers that resolve late can no longer touch the tree
    jest.advanceTimersByTime(1000);

    expect(treeSortable.treeState).toBeNull();
    expect(treeSortable.isCollapsed(nodeB)).toBe(true);
    expect(nodeC.parentNode).toBe(root);
  });

  it('completes a full re-parent through the touch sensor', () => {
    const moveSpy = jest.fn();

    treeSortable.on('tree:move', moveSpy);

    touchStart(rowOf(nodeA2));
    waitForDragDelay();
    touchHover(nodeC, 'after');

    expect(moveSpy).toHaveBeenCalledTimes(1);
    expect(moveSpy.mock.calls[0][0].parent).toBe(root);

    touchRelease(rowOf(nodeC), {
      touches: [{pageX: 10, pageY: yAt(nodeC, 'after')}],
    });

    expect(nodeA2.parentNode).toBe(root);
    expect(nodeA2.previousElementSibling).toBe(nodeC);
    // the untouched subtree keeps identity
    expect(nodeA1.contains(nodeA1X)).toBe(true);
  });

  it('fires tree:move before the child list exists and leaves none when rejected', () => {
    treeSortable.on('tree:move', () => {
      // while the event is dispatching the leaf must not have gained a list
      expect(childrenList(nodeC)).toBeNull();
    });
    treeSortable.on('tree:move', (event) => {
      if (event.before === null && event.parent !== root) {
        event.cancel();
      }
    });

    startDrag(nodeB1);
    hover(nodeC, 'middle');

    // the rejected candidate never attached the lazy list
    expect(childrenList(nodeC)).toBeNull();
    expect(treeSortable.treeState.currentLegal).toBe(false);

    stopDrag();

    expect(childrenList(nodeC)).toBeNull();
    expect(nodeB1.parentNode).toBe(childrenList(nodeB));
  });

  it('does not re-fire tree:move when re-hovering the same leaf middle zone', () => {
    const moveSpy = jest.fn();

    treeSortable.on('tree:move', moveSpy);

    startDrag(nodeB1);
    hover(nodeC, 'middle');
    hover(nodeC, 'middle');
    hover(nodeC, 'middle');

    expect(moveSpy).toHaveBeenCalledTimes(1);

    treeSortable.cancel();
  });

  it('preserves originally expanded branches across an auto-expand drag', () => {
    // A starts expanded and must never gain data-collapsed
    expect(treeSortable.isCollapsed(nodeA)).toBe(false);

    startDrag(nodeC);
    hover(nodeD, 'middle');
    jest.advanceTimersByTime(401);
    expect(treeSortable.isCollapsed(nodeD)).toBe(false);

    treeSortable.cancel();

    expect(treeSortable.isCollapsed(nodeD)).toBe(true);
    expect(treeSortable.isCollapsed(nodeA)).toBe(false);
    expect(childrenList(nodeA)).not.toBeNull();
  });
});
