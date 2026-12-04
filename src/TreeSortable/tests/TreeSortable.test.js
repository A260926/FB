import {
  createSandbox,
  clickMouse,
  moveMouse,
  releaseMouse,
  touchStart,
  touchMove,
  touchRelease,
  triggerEvent,
  waitForDragDelay,
  DRAG_DELAY,
} from 'helper';

import TreeSortable from '..';

const sampleMarkup = `
  <ol class="tree-root">
    <li data-node>
      <div data-row><span class="title">Section A</span></div>
      <ol data-children>
        <li data-node>
          <div data-row><span class="title">Block A1</span></div>
          <ol data-children></ol>
        </li>
        <li data-node data-collapsed>
          <div data-row><span class="title">Block A2</span></div>
          <ol data-children></ol>
        </li>
      </ol>
    </li>
    <li data-node data-collapsed>
      <div data-row><span class="title">Section B</span></div>
      <ol data-children>
        <li data-node>
          <div data-row><span class="title">Block B1</span></div>
          <ol data-children></ol>
        </li>
      </ol>
    </li>
    <li data-node data-collapsed>
      <div data-row><span class="title">Section D</span></div>
      <ol data-children>
        <li data-node>
          <div data-row><span class="title">Block D1</span></div>
          <ol data-children></ol>
        </li>
      </ol>
    </li>
    <li data-node>
      <div data-row><span class="title">Block C</span></div>
      <ol data-children></ol>
    </li>
  </ol>
  <ol class="tree-root tree-root--empty"></ol>
`;

const ROW_HEIGHT = 30;
const TOP_ZONE = 5;
const MIDDLE_ZONE = 15;
const BOTTOM_ZONE = 25;

function rowOf(node) {
  return [...node.children].find((child) => child.hasAttribute('data-row'));
}

function childrenOf(node) {
  return [...node.children].find((child) =>
    child.hasAttribute('data-children'),
  );
}

function nodesOf(list) {
  return [...list.children].filter((child) => child.hasAttribute('data-node'));
}

function stubRowRects(root) {
  root.querySelectorAll('[data-row]').forEach((row) => {
    row.getBoundingClientRect = () => ({
      top: 0,
      left: 0,
      right: 100,
      bottom: ROW_HEIGHT,
      width: 100,
      height: ROW_HEIGHT,
      x: 0,
      y: 0,
    });
  });
}

describe('TreeSortable', () => {
  let sandbox;
  let treeSortable;
  let root;
  let emptyRoot;
  let aNode;
  let a1Node;
  let a2Node;
  let bNode;
  let b1Node;
  let dNode;
  let d1Node;
  let cNode;
  let aChildren;
  let bChildren;
  let dChildren;
  let cChildren;

  beforeEach(() => {
    sandbox = createSandbox(sampleMarkup);
    const roots = sandbox.querySelectorAll('.tree-root');
    root = roots[0];
    emptyRoot = roots[1];

    [aNode, bNode, dNode, cNode] = [...root.children];
    aChildren = childrenOf(aNode);
    [a1Node, a2Node] = [...aChildren.children];
    bChildren = childrenOf(bNode);
    [b1Node] = [...bChildren.children];
    dChildren = childrenOf(dNode);
    [d1Node] = [...dChildren.children];
    cChildren = childrenOf(cNode);

    stubRowRects(sandbox);

    treeSortable = new TreeSortable(roots, {
      delay: DRAG_DELAY,
    });
  });

  afterEach(() => {
    treeSortable.destroy();
    sandbox.remove();
  });

  it('reparents a node with its whole subtree, keeping identity and listeners', () => {
    const treeMove = jest.fn();
    treeSortable.on('tree:move', treeMove);

    let rowClicks = 0;
    const cRow = rowOf(cNode);
    cRow.addEventListener('click', () => {
      rowClicks += 1;
    });

    clickMouse(cRow);
    waitForDragDelay();

    expect(treeSortable.isDragging()).toBe(true);

    moveMouse(rowOf(a2Node), {clientY: BOTTOM_ZONE});

    expect(treeMove).toHaveBeenCalledTimes(1);

    const moveEvent = treeMove.mock.calls[0][0];
    expect(moveEvent.type).toBe('tree:move');
    expect(moveEvent.cancelable).toBe(true);
    expect(moveEvent.node).toBe(cNode);
    expect(moveEvent.parent).toBe(aChildren);
    expect(moveEvent.before).toBeNull();

    // only the temporary preview copy moved so far
    expect(treeSortable.source.parentNode).toBe(aChildren);
    expect(cNode.parentNode).toBe(root);

    releaseMouse(treeSortable.source);

    expect(nodesOf(root)).toHaveOrder([aNode, bNode, dNode]);
    expect(nodesOf(aChildren)).toHaveOrder([a1Node, a2Node, cNode]);

    // the original node and its descendants kept their identity
    expect(aChildren.lastElementChild).toBe(cNode);
    expect(childrenOf(cNode)).toBe(cChildren);
    expect(rowOf(cNode)).toBe(cRow);

    // business listeners on the moved subtree still work
    cRow.dispatchEvent(new Event('click', {bubbles: true}));
    expect(rowClicks).toBe(1);
  });

  it('inserts before and after nodes based on the hovered row third', () => {
    const treeMove = jest.fn();
    treeSortable.on('tree:move', treeMove);

    clickMouse(rowOf(cNode));
    waitForDragDelay();

    moveMouse(rowOf(a2Node), {clientY: BOTTOM_ZONE});

    expect(treeMove).toHaveBeenCalledTimes(1);
    expect(aChildren.lastElementChild).toBe(treeSortable.source);

    moveMouse(rowOf(a1Node), {clientY: TOP_ZONE});

    expect(treeMove).toHaveBeenCalledTimes(2);

    const moveEvent = treeMove.mock.calls[1][0];
    expect(moveEvent.parent).toBe(aChildren);
    expect(moveEvent.before).toBe(a1Node);

    expect(aChildren.firstElementChild).toBe(treeSortable.source);

    releaseMouse(treeSortable.source);

    expect(nodesOf(aChildren)).toHaveOrder([cNode, a1Node, a2Node]);
  });

  it('rejects dropping a node into its own descendants, including preview copy descendants', () => {
    const treeMove = jest.fn();
    treeSortable.on('tree:move', treeMove);

    clickMouse(rowOf(aNode));
    waitForDragDelay();

    // hovering a descendant of the dragged node is illegal
    moveMouse(rowOf(a1Node), {clientY: MIDDLE_ZONE});

    // hovering a descendant of the temporary preview copy is illegal too
    const previewA1 = nodesOf(childrenOf(treeSortable.source))[0];
    moveMouse(rowOf(previewA1), {clientY: MIDDLE_ZONE});

    expect(treeMove).not.toHaveBeenCalled();

    releaseMouse(treeSortable.source);

    expect(nodesOf(root)).toHaveOrder([aNode, bNode, dNode, cNode]);
    expect(nodesOf(aChildren)).toHaveOrder([a1Node, a2Node]);
  });

  it('never expands a collapsed descendant of the dragged subtree, even after waiting', () => {
    const treeMove = jest.fn();
    treeSortable.on('tree:move', treeMove);

    clickMouse(rowOf(aNode));
    waitForDragDelay();

    // the preview copy carries a collapsed clone of A2
    const previewA2 = nodesOf(childrenOf(treeSortable.source))[1];
    expect(previewA2.hasAttribute('data-collapsed')).toBe(true);

    moveMouse(rowOf(previewA2), {clientY: MIDDLE_ZONE});
    jest.advanceTimersByTime(1000);

    expect(previewA2.hasAttribute('data-collapsed')).toBe(true);
    expect(a2Node.hasAttribute('data-collapsed')).toBe(true);
    expect(treeMove).not.toHaveBeenCalled();

    releaseMouse(treeSortable.source);

    expect(nodesOf(root)).toHaveOrder([aNode, bNode, dNode, cNode]);
  });

  it('does not expand a collapsed node before the expand delay elapsed', () => {
    const treeMove = jest.fn();
    treeSortable.on('tree:move', treeMove);

    clickMouse(rowOf(cNode));
    waitForDragDelay();

    moveMouse(rowOf(bNode), {clientY: MIDDLE_ZONE});
    jest.advanceTimersByTime(399);

    expect(bNode.hasAttribute('data-collapsed')).toBe(true);
    expect(treeMove).not.toHaveBeenCalled();

    // moving to the top zone cancels the wait, which restarts from zero
    moveMouse(rowOf(bNode), {clientY: TOP_ZONE});

    expect(treeMove).toHaveBeenCalledTimes(1);
    expect(treeMove.mock.calls[0][0].before).toBe(bNode);

    moveMouse(rowOf(bNode), {clientY: MIDDLE_ZONE});
    jest.advanceTimersByTime(399);

    expect(bNode.hasAttribute('data-collapsed')).toBe(true);

    // releasing while the expand is still pending reverts the whole drag
    releaseMouse(treeSortable.source);

    expect(nodesOf(root)).toHaveOrder([aNode, bNode, dNode, cNode]);
    expect(nodesOf(bChildren)).toHaveOrder([b1Node]);

    // the pending timer was cleared, so it cannot expand the branch late
    jest.advanceTimersByTime(1000);
    expect(bNode.hasAttribute('data-collapsed')).toBe(true);
  });

  it('cancels the pending expand of branch A when moving to branch B in time', () => {
    const treeMove = jest.fn();
    treeSortable.on('tree:move', treeMove);

    clickMouse(rowOf(cNode));
    waitForDragDelay();

    moveMouse(rowOf(bNode), {clientY: MIDDLE_ZONE});
    jest.advanceTimersByTime(200);

    moveMouse(rowOf(dNode), {clientY: MIDDLE_ZONE});
    jest.advanceTimersByTime(400);

    // branch A never expanded, its timer was canceled by the switch
    expect(bNode.hasAttribute('data-collapsed')).toBe(true);
    expect(dNode.hasAttribute('data-collapsed')).toBe(false);

    expect(treeMove).toHaveBeenCalledTimes(1);

    const moveEvent = treeMove.mock.calls[0][0];
    expect(moveEvent.node).toBe(cNode);
    expect(moveEvent.parent).toBe(dChildren);
    expect(moveEvent.before).toBeNull();

    expect(treeSortable.source.parentNode).toBe(dChildren);

    releaseMouse(treeSortable.source);

    expect(nodesOf(dChildren)).toHaveOrder([d1Node, cNode]);
    // the expanded branch houses the dropped subtree, so it stays open
    expect(dNode.hasAttribute('data-collapsed')).toBe(false);
  });

  it('collapses branches expanded in passing on drop, but keeps the ones housing the subtree', () => {
    clickMouse(rowOf(cNode));
    waitForDragDelay();

    moveMouse(rowOf(bNode), {clientY: MIDDLE_ZONE});
    jest.advanceTimersByTime(400);

    expect(bNode.hasAttribute('data-collapsed')).toBe(false);
    expect(treeSortable.source.parentNode).toBe(bChildren);

    moveMouse(rowOf(dNode), {clientY: MIDDLE_ZONE});
    jest.advanceTimersByTime(400);

    expect(treeSortable.source.parentNode).toBe(dChildren);

    releaseMouse(treeSortable.source);

    expect(nodesOf(dChildren)).toHaveOrder([d1Node, cNode]);
    expect(dNode.hasAttribute('data-collapsed')).toBe(false);
    // branch B was only expanded in passing and collapsed again
    expect(bNode.hasAttribute('data-collapsed')).toBe(true);
    expect(nodesOf(bChildren)).toHaveOrder([b1Node]);
  });

  it('restores auto expanded branches on cancel, but keeps button toggled ones', () => {
    clickMouse(rowOf(cNode));
    waitForDragDelay();

    moveMouse(rowOf(bNode), {clientY: MIDDLE_ZONE});
    jest.advanceTimersByTime(400);

    expect(bNode.hasAttribute('data-collapsed')).toBe(false);

    // the panel's own expand button toggles another branch while dragging
    treeSortable.setExpanded(dNode, true);

    treeSortable.cancel();

    expect(nodesOf(root)).toHaveOrder([aNode, bNode, dNode, cNode]);
    // auto expanded branch restored, button toggled branch kept
    expect(bNode.hasAttribute('data-collapsed')).toBe(true);
    expect(dNode.hasAttribute('data-collapsed')).toBe(false);
    expect(nodesOf(bChildren)).toHaveOrder([b1Node]);
  });

  it('cancel() returns to the start list and sibling, keeps identity and allows dragging again', () => {
    const treeMove = jest.fn();
    treeSortable.on('tree:move', treeMove);

    clickMouse(rowOf(cNode));
    waitForDragDelay();
    moveMouse(rowOf(a2Node), {clientY: BOTTOM_ZONE});

    expect(treeMove).toHaveBeenCalledTimes(1);

    treeSortable.cancel();
    releaseMouse(document.body);

    expect(nodesOf(root)).toHaveOrder([aNode, bNode, dNode, cNode]);
    expect(nodesOf(root)[3]).toBe(cNode);
    expect(nodesOf(aChildren)).toHaveOrder([a1Node, a2Node]);

    // a following drag works normally and does not double fire events
    clickMouse(rowOf(cNode));
    waitForDragDelay();
    moveMouse(rowOf(a2Node), {clientY: BOTTOM_ZONE});

    expect(treeMove).toHaveBeenCalledTimes(2);

    releaseMouse(treeSortable.source);

    expect(nodesOf(aChildren)).toHaveOrder([a1Node, a2Node, cNode]);
    expect(aChildren.lastElementChild).toBe(cNode);
    expect(childrenOf(cNode)).toBe(cChildren);
    expect(nodesOf(root)).toHaveOrder([aNode, bNode, dNode]);
  });

  it('keeps the last accepted preview on rejected candidates and reverts when released there', () => {
    const treeMove = jest.fn((event) => {
      if (event.before === a1Node) {
        event.cancel();
      }
    });
    treeSortable.on('tree:move', treeMove);

    clickMouse(rowOf(cNode));
    waitForDragDelay();

    moveMouse(rowOf(a2Node), {clientY: BOTTOM_ZONE});

    expect(treeMove).toHaveBeenCalledTimes(1);
    expect(aChildren.lastElementChild).toBe(treeSortable.source);

    // candidate before A1 gets rejected, the preview stays after A2
    moveMouse(rowOf(a1Node), {clientY: TOP_ZONE});

    expect(treeMove).toHaveBeenCalledTimes(2);
    expect(aChildren.lastElementChild).toBe(treeSortable.source);

    // releasing on the illegal position reverts the whole drag operation
    // instead of committing the last accepted preview position
    releaseMouse(treeSortable.source);

    expect(nodesOf(root)).toHaveOrder([aNode, bNode, dNode, cNode]);
    expect(nodesOf(aChildren)).toHaveOrder([a1Node, a2Node]);
  });

  it('allows dropping directly into an empty root list', () => {
    const treeMove = jest.fn();
    treeSortable.on('tree:move', treeMove);

    clickMouse(rowOf(cNode));
    waitForDragDelay();

    moveMouse(emptyRoot, {clientY: 0});

    expect(treeMove).toHaveBeenCalledTimes(1);

    const moveEvent = treeMove.mock.calls[0][0];
    expect(moveEvent.parent).toBe(emptyRoot);
    expect(moveEvent.before).toBeNull();

    releaseMouse(treeSortable.source);

    expect(nodesOf(emptyRoot)).toHaveOrder([cNode]);
    expect(nodesOf(root)).toHaveOrder([aNode, bNode, dNode]);
  });

  it('only starts dragging from the title row', () => {
    const dragStart = jest.fn();
    treeSortable.on('drag:start', dragStart);

    clickMouse(childrenOf(cNode));
    waitForDragDelay();

    expect(dragStart).not.toHaveBeenCalled();
    expect(treeSortable.isDragging()).toBe(false);

    releaseMouse(document.body);

    // nested rows grab their own node, not an ancestor
    clickMouse(rowOf(a1Node));
    waitForDragDelay();

    expect(dragStart).toHaveBeenCalledTimes(1);
    expect(dragStart.mock.calls[0][0].originalSource).toBe(a1Node);

    releaseMouse(treeSortable.source);
  });

  it('cancels the drag operation on Escape', () => {
    clickMouse(rowOf(cNode));
    waitForDragDelay();
    moveMouse(rowOf(a2Node), {clientY: BOTTOM_ZONE});

    expect(treeSortable.source.parentNode).toBe(aChildren);

    triggerEvent(document, 'keydown', {key: 'Escape'});
    releaseMouse(document.body);

    expect(nodesOf(root)).toHaveOrder([aNode, bNode, dNode, cNode]);
    expect(nodesOf(aChildren)).toHaveOrder([a1Node, a2Node]);
  });

  it('reverts and cleans up when destroyed during a drag', () => {
    clickMouse(rowOf(cNode));
    waitForDragDelay();
    moveMouse(rowOf(a2Node), {clientY: BOTTOM_ZONE});

    expect(treeSortable.source.parentNode).toBe(aChildren);

    treeSortable.destroy();

    expect(nodesOf(root)).toHaveOrder([aNode, bNode, dNode, cNode]);
    expect(nodesOf(aChildren)).toHaveOrder([a1Node, a2Node]);
    expect(sandbox.querySelector('.draggable-mirror')).toBeNull();

    releaseMouse(document.body);

    expect(nodesOf(root)).toHaveOrder([aNode, bNode, dNode, cNode]);
  });

  it('reparents with the touch sensor and reverts on touchcancel', () => {
    touchStart(rowOf(cNode));
    waitForDragDelay();
    touchMove(rowOf(a2Node), {touches: [{pageX: 0, pageY: BOTTOM_ZONE}]});

    expect(treeSortable.source.parentNode).toBe(aChildren);

    triggerEvent(document, 'touchcancel', {
      touches: [{pageX: 0, pageY: BOTTOM_ZONE}],
    });

    expect(nodesOf(root)).toHaveOrder([aNode, bNode, dNode, cNode]);
    expect(nodesOf(aChildren)).toHaveOrder([a1Node, a2Node]);

    // a following touch drag commits normally
    touchStart(rowOf(cNode));
    waitForDragDelay();
    touchMove(rowOf(a2Node), {touches: [{pageX: 0, pageY: BOTTOM_ZONE}]});
    touchRelease(treeSortable.source, {
      touches: [{pageX: 0, pageY: BOTTOM_ZONE}],
    });

    expect(nodesOf(aChildren)).toHaveOrder([a1Node, a2Node, cNode]);
    expect(nodesOf(root)).toHaveOrder([aNode, bNode, dNode]);
  });

  it('toggles collapsed state through setExpanded outside of a drag', () => {
    expect(bNode.hasAttribute('data-collapsed')).toBe(true);

    treeSortable.setExpanded(bNode, true);
    expect(bNode.hasAttribute('data-collapsed')).toBe(false);

    treeSortable.setExpanded(bNode, false);
    expect(bNode.hasAttribute('data-collapsed')).toBe(true);
  });
});
