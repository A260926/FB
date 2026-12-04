'use strict';

/*
 * Keyed ports test suite for the Drawflow production implementation.
 *
 * The runner (task_support/run.cjs) loads src/drawflow.js through esbuild,
 * boots a JSDOM window and calls:
 *
 *   run({ assert, Drawflow, window, document })
 *
 * Every editor here is a real Drawflow instance mounted in the shared
 * document; connections are created through the public addConnection API and
 * through dispatched DOM mouse events on the actual port elements (the same
 * entry point as a user dragging a wire).
 */

function createEditor(Drawflow, document) {
  const container = document.createElement('div');
  container.className = 'keyed-test-canvas';
  container.style.width = '1280px';
  container.style.height = '900px';
  document.body.appendChild(container);
  const editor = new Drawflow(container);
  editor.start();
  editor.reroute = true;
  return { editor, container };
}

function recordEvents(editor) {
  const rec = { changed: [], removed: [], created: [], canceled: [], selected: [] };
  editor.on('nodePortsChanged', (payload) => rec.changed.push(payload));
  editor.on('connectionRemoved', (payload) => rec.removed.push(payload));
  editor.on('connectionCreated', (payload) => rec.created.push(payload));
  editor.on('connectionCancel', (payload) => rec.canceled.push(payload));
  editor.on('connectionSelected', (payload) => rec.selected.push(payload));
  return rec;
}

function dispatchEvent(target, win, type, init) {
  const event = new win.MouseEvent(type, Object.assign({
    bubbles: true,
    cancelable: true,
    button: 0
  }, init || {}));
  target.dispatchEvent(event);
  return event;
}

/* Drive the real mousedown -> mousemove -> mouseup drag entry point. */
function dragConnect(win, container, sourceEl, targetEl) {
  dispatchEvent(sourceEl, win, 'mousedown', { clientX: 40, clientY: 40 });
  dispatchEvent(container, win, 'mousemove', { clientX: 180, clientY: 180 });
  dispatchEvent(targetEl, win, 'mouseup', { clientX: 320, clientY: 180 });
}

function nodeEl(container, id) {
  return container.querySelector('#node-' + id);
}

function portEl(container, id, side, ref, byKey) {
  const root = nodeEl(container, id).querySelector('.' + side + 's');
  if (byKey) {
    return root.querySelector('.' + side + '[data-port-key="' + ref + '"]');
  }
  return root.querySelector('.' + side + '.' + side + '_' + ref);
}

function connectionSvg(container, outId, inId, outClass, inClass) {
  return container.querySelector(
    'svg.connection.node_in_node-' + inId +
    '.node_out_node-' + outId +
    '.' + outClass + '.' + inClass
  );
}

function portKeyOrder(container, id, side) {
  return Array.from(nodeEl(container, id).querySelectorAll('.' + side + 's .' + side))
    .map((el) => el.getAttribute('data-port-key'));
}

function portSerialOrder(container, id, side) {
  return Array.from(nodeEl(container, id).querySelectorAll('.' + side + 's .' + side))
    .map((el) => el.classList[1]);
}

async function run({ assert, Drawflow, window, document }) {
  /* ------------------------------------------------------------------ */
  /* Editor E: bilateral swap, crossed multi-port links, reroute/selection,
     add/delete with real connectionRemoved events, self-connection swap.  */
  /* ------------------------------------------------------------------ */
  const ESetup = createEditor(Drawflow, document);
  const E = ESetup.editor;
  const ec = ESetup.container;
  const events = recordEvents(E);

  // First nodePortsChanged listener must observe the finished model and DOM.
  let firstChangeObserved = null;
  E.on('nodePortsChanged', (payload) => {
    if (payload.nodeId === '2' && payload.inputs.after[0] && payload.inputs.after[0].key === 'c-in-a') {
      firstChangeObserved = {
        modelInputKey: E.getNodeFromId(2).inputs.input_1.key,
        domInputKeys: portKeyOrder(ec, 2, 'input'),
        domOutputKeys: portKeyOrder(ec, 2, 'output'),
        firstLabel: portEl(ec, 2, 'input', 'c-in-a', true).querySelector('.port-label').textContent
      };
    }
  });

  const S = E.addNode('source', 0, 3, 40, 40, 'src-node', {}, '<div class="box">Source</div>');
  const C = E.addNode('cond', 3, 3, 340, 20, 'cond-node', {}, '<div class="box">Condition</div>');
  const D = E.addNode('sink', 3, 0, 720, 40, 'dst-node', {}, '<div class="box">Sink</div>');
  const U = E.addNode('self', 3, 3, 340, 380, 'self-node', {}, '<div class="box">Self</div>');
  assert.deepEqual([S, C, D, U], [1, 2, 3, 4]);

  // One connection through the DOM drag entry (output_1 -> input_1).
  dragConnect(window, ec, portEl(ec, S, 'output', 1), portEl(ec, C, 'input', 1));
  assert.equal(events.created.length, 1);
  assert.ok(connectionSvg(ec, S, C, 'output_1', 'input_1'), 'DOM drag created S.output_1 -> C.input_1');

  // Remaining parallel links between the same pair.
  E.addConnection(S, C, 'output_2', 'input_2');
  E.addConnection(S, C, 'output_3', 'input_3');

  // Crossed links C -> D (out_1 reaches in_3, out_3 reaches in_1).
  E.addConnection(C, D, 'output_1', 'input_3');
  E.addConnection(C, D, 'output_2', 'input_2');
  E.addConnection(C, D, 'output_3', 'input_1');

  // A crossed pair of self-connections on U; both ends belong to U.
  E.addConnection(U, U, 'output_1', 'input_1');
  E.addConnection(U, U, 'output_3', 'input_3');

  assert.equal(events.created.length, 8);
  assert.equal(ec.querySelectorAll('svg.connection').length, 8);

  /* ---- First call on C: positional adoption of keys + labels --------- */
  const firstCall = E.setNodePorts(C, {
    inputs: [
      { key: 'c-in-a', label: '输入 A' },
      { key: 'c-in-b', label: '输入 B' },
      { key: 'c-in-c', label: '输入 C' }
    ],
    outputs: [
      { key: 'c-out-a', label: '分支 A' },
      { key: 'c-out-b', label: '分支 B' },
      { key: 'c-out-c', label: '分支 C' }
    ]
  });
  assert.deepEqual(firstCall, { ok: true, reason: 'ok' });
  assert.equal(events.changed.length, 1);
  assert.ok(firstChangeObserved, 'listener saw the first nodePortsChanged');
  assert.deepEqual(firstChangeObserved, {
    modelInputKey: 'c-in-a',
    domInputKeys: ['c-in-a', 'c-in-b', 'c-in-c'],
    domOutputKeys: ['c-out-a', 'c-out-b', 'c-out-c'],
    firstLabel: '输入 A'
  });

  const p1 = events.changed[0];
  assert.equal(p1.nodeId, String(C));
  assert.equal(p1.module, 'Home');
  assert.deepEqual(p1.inputs.before.map((x) => x.serial), ['input_1', 'input_2', 'input_3']);
  assert.ok(p1.inputs.before.every((x) => x.key === null), 'legacy ports had no key before first call');
  assert.deepEqual(p1.inputs.after.map((x) => x.key), ['c-in-a', 'c-in-b', 'c-in-c']);
  assert.deepEqual(p1.outputs.changes.map((x) => x.action), ['adopt', 'adopt', 'adopt']);
  assert.deepEqual(p1.inputs.serialMap, { input_1: 'input_1', input_2: 'input_2', input_3: 'input_3' });

  const cAfterFirst = E.getNodeFromId(C);
  assert.equal(cAfterFirst.inputs.input_1.key, 'c-in-a');
  assert.equal(cAfterFirst.inputs.input_1.label, '输入 A');
  assert.equal(cAfterFirst.outputs.output_3.key, 'c-out-c');
  assert.equal(cAfterFirst.outputs.output_3.label, '分支 C');
  assert.deepEqual(portSerialOrder(ec, C, 'input'), ['input_1', 'input_2', 'input_3']);
  assert.deepEqual(portSerialOrder(ec, C, 'output'), ['output_1', 'output_2', 'output_3']);
  assert.deepEqual(
    Array.from(nodeEl(ec, C).querySelectorAll('.inputs .port-label')).map((el) => el.textContent),
    ['输入 A', '输入 B', '输入 C']
  );
  // First keyed call must not pretend reordering as remove+add connections.
  assert.equal(events.removed.length, 0);
  assert.equal(events.created.length, 8);
  assert.ok(connectionSvg(ec, S, C, 'output_1', 'input_1'));
  assert.ok(connectionSvg(ec, C, D, 'output_1', 'input_3'));

  /* ---- Reroute point + selected line on the crossed C.out_1->D.in_3 - */
  const rerouteSvg = connectionSvg(ec, C, D, 'output_1', 'input_3');
  assert.ok(rerouteSvg, 'crossed reroute candidate exists');
  const reroutePath = rerouteSvg.querySelector('.main-path');
  dispatchEvent(reroutePath, window, 'mousedown', { clientX: 110, clientY: 120 });
  assert.equal(E.connection_selected, reroutePath);
  assert.ok(reroutePath.classList.contains('selected'));
  reroutePath.dispatchEvent(new window.MouseEvent('dblclick', { bubbles: true, cancelable: true }));
  const reroutePoint = rerouteSvg.querySelector('.point');
  assert.ok(reroutePoint, 'reroute point added through dblclick entry');
  const rrRecordBefore = E.getNodeFromId(C).outputs.output_1.connections
    .find((r) => r.node === String(D) && r.output === 'input_3');
  assert.ok(rrRecordBefore.points && rrRecordBefore.points.length === 1);
  // Live references prove the reroute data object travels with the port.
  const liveRrPortBefore = E.drawflow.drawflow.Home.data[String(C)].outputs.output_1;
  const liveRrRecordBefore = liveRrPortBefore.connections
    .find((r) => r.node === String(D) && r.output === 'input_3');
  const liveRrPointsBefore = liveRrRecordBefore.points;
  // Upstream clears the selection while adding the reroute; re-select so the
  // swap below exercises a selected line surviving a port reconciliation.
  dispatchEvent(reroutePath, window, 'mousedown', { clientX: 110, clientY: 120 });
  assert.equal(E.connection_selected, reroutePath);
  assert.ok(reroutePath.classList.contains('selected'));

  /* ---- Capture DOM identity refs that must be reused ---------------- */
  const cInAEl = portEl(ec, C, 'input', 'c-in-a', true);
  const cInCEl = portEl(ec, C, 'input', 'c-in-c', true);
  const cOutAEl = portEl(ec, C, 'output', 'c-out-a', true);
  const cOutCEl = portEl(ec, C, 'output', 'c-out-c', true);
  let directPortListeners = 0;
  cInAEl.addEventListener('click', () => { directPortListeners += 1; });

  /* ---- Bilateral swap of the first and third ports on C ------------- */
  const swapCall = E.setNodePorts(C, {
    inputs: [
      { key: 'c-in-c', label: '输入 C' },
      { key: 'c-in-b', label: '输入 B' },
      { key: 'c-in-a', label: '输入 A' }
    ],
    outputs: [
      { key: 'c-out-c', label: '分支 C' },
      { key: 'c-out-b', label: '分支 B' },
      { key: 'c-out-a', label: '<b>分支 A</b>' }
    ]
  });
  assert.ok(swapCall.ok, 'bilateral swap accepted');
  assert.equal(events.changed.length, 2);
  const p2 = events.changed[1];
  const inChanges = Object.fromEntries(p2.inputs.changes.map((c) => [c.key, [c.fromSerial, c.toSerial]]));
  const outChanges = Object.fromEntries(p2.outputs.changes.map((c) => [c.key, [c.fromSerial, c.toSerial]]));
  assert.deepEqual(inChanges['c-in-a'], ['input_1', 'input_3']);
  assert.deepEqual(inChanges['c-in-c'], ['input_3', 'input_1']);
  assert.deepEqual(outChanges['c-out-a'], ['output_1', 'output_3']);
  assert.deepEqual(outChanges['c-out-c'], ['output_3', 'output_1']);
  assert.deepEqual(p2.inputs.serialMap, { input_3: 'input_1', input_2: 'input_2', input_1: 'input_3' });
  assert.deepEqual(p2.outputs.serialMap, { output_3: 'output_1', output_2: 'output_2', output_1: 'output_3' });

  // Display order and consecutive serial numbering.
  assert.deepEqual(portKeyOrder(ec, C, 'input'), ['c-in-c', 'c-in-b', 'c-in-a']);
  assert.deepEqual(portKeyOrder(ec, C, 'output'), ['c-out-c', 'c-out-b', 'c-out-a']);
  assert.deepEqual(portSerialOrder(ec, C, 'input'), ['input_1', 'input_2', 'input_3']);
  assert.deepEqual(portSerialOrder(ec, C, 'output'), ['output_1', 'output_2', 'output_3']);

  // Retained port DOM nodes are the same elements (listeners survive).
  assert.equal(portEl(ec, C, 'input', 'c-in-a', true), cInAEl);
  assert.equal(portEl(ec, C, 'input', 'c-in-c', true), cInCEl);
  assert.equal(portEl(ec, C, 'output', 'c-out-a', true), cOutAEl);
  assert.equal(portEl(ec, C, 'output', 'c-out-c', true), cOutCEl);
  cInAEl.dispatchEvent(new window.MouseEvent('click', { bubbles: true }));
  assert.equal(directPortListeners, 1, 'listener attached directly to a reused port still fires');

  // Labels are plain text; markup in a label is never injected as HTML.
  const swappedALabel = portEl(ec, C, 'output', 'c-out-a', true).querySelector('.port-label');
  assert.equal(swappedALabel.textContent, '<b>分支 A</b>');
  assert.equal(swappedALabel.querySelector('b'), null);

  // The selected rerouted line SVG/path/point are reused and keep selection.
  assert.equal(E.connection_selected, reroutePath, 'selected path element retained');
  assert.ok(reroutePath.classList.contains('selected'), 'selected class retained');
  assert.equal(rerouteSvg.isConnected, true, 'retained connection SVG stays in document');
  assert.equal(rerouteSvg.querySelector('.point'), reroutePoint, 'reroute point DOM reused');
  assert.deepEqual(Array.from(rerouteSvg.classList), [
    'connection',
    'node_in_node-' + D,
    'node_out_node-' + C,
    'output_3',
    'input_3'
  ], 'rerouted line classes follow the new output serial in canonical order');
  assert.ok(reroutePath.getAttribute('d') && reroutePath.getAttribute('d').trim().indexOf('M') === 0,
    'curve path redrawn after renumbering');

  // Model ownership: every line stays on its logical endpoints.
  const Cm = E.getNodeFromId(C);
  const Sm = E.getNodeFromId(S);
  const Dm = E.getNodeFromId(D);
  assert.deepEqual(Cm.inputs.input_1.connections, [{ node: String(S), input: 'output_3' }]);
  assert.deepEqual(Cm.inputs.input_2.connections, [{ node: String(S), input: 'output_2' }]);
  assert.deepEqual(Cm.inputs.input_3.connections, [{ node: String(S), input: 'output_1' }]);
  assert.deepEqual(Sm.outputs.output_1.connections, [{ node: String(C), output: 'input_3' }]);
  assert.deepEqual(Sm.outputs.output_2.connections, [{ node: String(C), output: 'input_2' }]);
  assert.deepEqual(Sm.outputs.output_3.connections, [{ node: String(C), output: 'input_1' }]);
  assert.deepEqual(Cm.outputs.output_1.connections.map((r) => ({ node: r.node, output: r.output })),
    [{ node: String(D), output: 'input_1' }]);
  assert.deepEqual(Cm.outputs.output_2.connections.map((r) => ({ node: r.node, output: r.output })),
    [{ node: String(D), output: 'input_2' }]);
  assert.deepEqual(Cm.outputs.output_3.connections.map((r) => ({ node: r.node, output: r.output })),
    [{ node: String(D), output: 'input_3' }]);
  assert.deepEqual(Dm.inputs.input_1.connections, [{ node: String(C), input: 'output_1' }]);
  assert.deepEqual(Dm.inputs.input_2.connections, [{ node: String(C), input: 'output_2' }]);
  assert.deepEqual(Dm.inputs.input_3.connections, [{ node: String(C), input: 'output_3' }]);
  const rrRecordAfter = Cm.outputs.output_3.connections[0];
  assert.ok(rrRecordAfter.points && rrRecordAfter.points.length === 1, 'reroute points travel with the line');
  const liveRrRecordAfter = E.drawflow.drawflow.Home.data[String(C)].outputs.output_3.connections[0];
  assert.equal(liveRrRecordAfter.points, liveRrPointsBefore, 'reroute points array reused with the logical line');

  // SVG class matrix matches the model; no line switched branch.
  assert.ok(connectionSvg(ec, S, C, 'output_1', 'input_3'));
  assert.ok(connectionSvg(ec, S, C, 'output_2', 'input_2'));
  assert.ok(connectionSvg(ec, S, C, 'output_3', 'input_1'));
  assert.ok(connectionSvg(ec, C, D, 'output_1', 'input_1'));
  assert.ok(connectionSvg(ec, C, D, 'output_2', 'input_2'));
  assert.ok(connectionSvg(ec, C, D, 'output_3', 'input_3'));
  assert.equal(ec.querySelectorAll('svg.connection.node_in_node-' + C + '.node_out_node-' + S + '.output_1.input_1').length, 0);
  assert.equal(ec.querySelectorAll('svg.connection.node_in_node-' + D + '.node_out_node-' + C + '.output_1.input_3').length, 0);
  assert.equal(ec.querySelectorAll('svg.connection').length, 8);
  assert.equal(events.removed.length, 0, 'reorder emits no connectionRemoved');
  assert.equal(events.created.length, 8, 'reorder emits no connectionCreated');
  assert.equal(events.changed.length, 2);

  /* ---- U: crossed self-connections, both ends renumber together ----- */
  assert.ok(E.setNodePorts(U, {
    inputs: [
      { key: 'u-in-1', label: 'U入1' },
      { key: 'u-in-2', label: 'U入2' },
      { key: 'u-in-3', label: 'U入3' }
    ],
    outputs: [
      { key: 'u-out-1', label: 'U出1' },
      { key: 'u-out-2', label: 'U出2' },
      { key: 'u-out-3', label: 'U出3' }
    ]
  }).ok);
  const selfA = connectionSvg(ec, U, U, 'output_1', 'input_1'); // u-out-1 <-> u-in-1
  const selfB = connectionSvg(ec, U, U, 'output_3', 'input_3'); // u-out-3 <-> u-in-3
  assert.ok(selfA && selfB);
  selfA.setAttribute('data-test-tag', 'A');
  selfB.setAttribute('data-test-tag', 'B');

  assert.ok(E.setNodePorts(U, {
    inputs: [
      { key: 'u-in-3', label: 'U入3' },
      { key: 'u-in-2', label: 'U入2' },
      { key: 'u-in-1', label: 'U入1' }
    ],
    outputs: [
      { key: 'u-out-3', label: 'U出3' },
      { key: 'u-out-2', label: 'U出2' },
      { key: 'u-out-1', label: 'U出1' }
    ]
  }).ok);

  // The two SVG elements keep their identity while their class pairs swap.
  assert.equal(ec.querySelector('svg.connection[data-test-tag="A"]'), selfA);
  assert.equal(ec.querySelector('svg.connection[data-test-tag="B"]'), selfB);
  assert.deepEqual(Array.from(selfA.classList), ['connection', 'node_in_node-' + U, 'node_out_node-' + U, 'output_3', 'input_3']);
  assert.deepEqual(Array.from(selfB.classList), ['connection', 'node_in_node-' + U, 'node_out_node-' + U, 'output_1', 'input_1']);
  assert.equal(ec.querySelectorAll('svg.connection.node_in_node-' + U + '.node_out_node-' + U + '.output_3.input_3').length, 1);
  assert.equal(ec.querySelectorAll('svg.connection.node_in_node-' + U + '.node_out_node-' + U + '.output_1.input_1').length, 1);
  const Um = E.getNodeFromId(U);
  assert.deepEqual(Um.outputs.output_3.connections, [{ node: String(U), output: 'input_3' }]);
  assert.deepEqual(Um.inputs.input_3.connections, [{ node: String(U), input: 'output_3' }]);
  assert.deepEqual(Um.outputs.output_1.connections, [{ node: String(U), output: 'input_1' }]);
  assert.deepEqual(Um.inputs.input_1.connections, [{ node: String(U), input: 'output_1' }]);
  assert.equal(ec.querySelectorAll('svg.connection').length, 8);
  assert.equal(events.removed.length, 0);

  /* ---- Add ports, then delete ports whose own lines are removed ----- */
  assert.ok(E.setNodePorts(C, {
    inputs: [
      { key: 'c-in-c', label: '输入 C' },
      { key: 'c-in-b', label: '输入 B' },
      { key: 'c-in-a', label: '输入 A' },
      { key: 'c-in-d', label: '输入 D' }
    ],
    outputs: [
      { key: 'c-out-c', label: '分支 C' },
      { key: 'c-out-b', label: '分支 B' },
      { key: 'c-out-a', label: '<b>分支 A</b>' },
      { key: 'c-out-d', label: '分支 D' }
    ]
  }).ok);
  assert.equal(portEl(ec, C, 'input', 'c-in-d', true).classList[1], 'input_4');
  assert.equal(portEl(ec, C, 'output', 'c-out-d', true).classList[1], 'output_4');
  assert.equal(E.getNodeFromId(C).inputs.input_4.connections.length, 0);
  assert.equal(E.getNodeFromId(C).outputs.output_4.connections.length, 0);

  const removedBeforeDelete = events.removed.length;
  assert.ok(E.setNodePorts(C, {
    inputs: [
      { key: 'c-in-c', label: '输入 C' },
      { key: 'c-in-a', label: '输入 A' },
      { key: 'c-in-d', label: '输入 D' }
    ],
    outputs: [
      { key: 'c-out-c', label: '分支 C' },
      { key: 'c-out-a', label: '<b>分支 A</b>' },
      { key: 'c-out-d', label: '分支 D' }
    ]
  }).ok);

  // Exactly the two lines owned by deleted ports emit connectionRemoved once.
  assert.equal(events.removed.length - removedBeforeDelete, 2);
  const deletedEvents = events.removed.slice(removedBeforeDelete)
    .map((p) => [p.output_id, p.input_id, p.output_class, p.input_class])
    .sort();
  assert.deepEqual(deletedEvents, [
    [String(S), String(C), 'output_2', 'input_2'],
    [String(C), String(D), 'output_2', 'input_2']
  ]);
  // Surviving lines follow the new serials; the reroute line moved to output_2.
  assert.ok(connectionSvg(ec, S, C, 'output_3', 'input_1'));
  assert.ok(connectionSvg(ec, S, C, 'output_1', 'input_2'));
  assert.ok(connectionSvg(ec, C, D, 'output_1', 'input_1'));
  assert.ok(connectionSvg(ec, C, D, 'output_2', 'input_3'));
  assert.equal(ec.querySelectorAll('svg.connection').length, 6);
  assert.equal(portEl(ec, C, 'input', 'c-in-b', true), null);
  assert.equal(portEl(ec, C, 'output', 'c-out-b', true), null);
  assert.equal(rerouteSvg.isConnected, true, 'rerouted surviving SVG still present');
  assert.equal(rerouteSvg.querySelector('.point'), reroutePoint);
  assert.equal(E.connection_selected, reroutePath);
  assert.equal(E.getNodeFromId(C).outputs.output_2.connections[0].points.length, 1);
  assert.equal(events.created.length, 8, 'port add/delete never creates connections');

  /* ---- Deleting both ends of one self-connection removes it once ---- */
  const removedBeforeSelfDelete = events.removed.length;
  assert.ok(E.setNodePorts(U, {
    inputs: [
      { key: 'u-in-3', label: 'U入3' },
      { key: 'u-in-2', label: 'U入2' }
    ],
    outputs: [
      { key: 'u-out-3', label: 'U出3' },
      { key: 'u-out-2', label: 'U出2' }
    ]
  }).ok);
  assert.equal(events.removed.length - removedBeforeSelfDelete, 1,
    'double-ended self line emits connectionRemoved exactly once');
  const selfDeleteEvent = events.removed[events.removed.length - 1];
  assert.deepEqual(
    [selfDeleteEvent.output_id, selfDeleteEvent.input_id, selfDeleteEvent.output_class, selfDeleteEvent.input_class],
    [String(U), String(U), 'output_3', 'input_3']
  );
  assert.equal(selfA.isConnected, false, 'deleted self line SVG removed');
  assert.equal(selfB.isConnected, true, 'the other crossed self line survives');
  assert.deepEqual(Array.from(selfB.classList), ['connection', 'node_in_node-' + U, 'node_out_node-' + U, 'output_1', 'input_1']);
  assert.equal(ec.querySelectorAll('svg.connection').length, 5);

  /* ---- Validation failures reject everything and change nothing ----- */
  const changedCountBeforeReject = events.changed.length;
  const svgCountBeforeReject = ec.querySelectorAll('svg.connection').length;
  const rejectCases = [
    ['null payload', () => E.setNodePorts(C, null), 'ports-payload-invalid'],
    ['missing sides', () => E.setNodePorts(C, {}), 'ports-list-not-array'],
    ['node missing', () => E.setNodePorts(999999, { inputs: [], outputs: [] }), 'node-not-found'],
    ['inputs not array', () => E.setNodePorts(C, { inputs: 'nope', outputs: [] }), 'ports-list-not-array'],
    ['outputs not array', () => E.setNodePorts(C, { inputs: [], outputs: {} }), 'ports-list-not-array'],
    ['duplicate input keys', () => E.setNodePorts(C, { inputs: [{ key: 'x' }, { key: 'x' }], outputs: [] }), 'port-key-duplicate'],
    ['duplicate output keys', () => E.setNodePorts(C, { inputs: [], outputs: [{ key: 'x' }, { key: 'x' }] }), 'port-key-duplicate'],
    ['empty input key', () => E.setNodePorts(C, { inputs: [{ key: '' }], outputs: [] }), 'port-key-empty'],
    ['non-string key', () => E.setNodePorts(C, { inputs: [{ key: 7 }], outputs: [] }), 'port-key-empty'],
    ['bad item', () => E.setNodePorts(C, { inputs: [null], outputs: [] }), 'port-item-invalid']
  ];
  for (const [label, call, reason] of rejectCases) {
    const result = call();
    assert.equal(result.ok, false, label + ' rejected');
    assert.equal(result.reason, reason, label + ' reason');
  }
  // First call on a fresh 3+3 port node with a shorter list is rejected.
  const N = E.addNode('fresh', 3, 3, 40, 640, '', {}, '<span>fresh</span>');
  const tooFew = E.setNodePorts(N, {
    inputs: [{ key: 'only-one' }],
    outputs: [{ key: 'o1' }, { key: 'o2' }, { key: 'o3' }]
  });
  assert.equal(tooFew.ok, false);
  assert.equal(tooFew.reason, 'ports-list-shorter-than-existing');
  assert.equal(nodeEl(ec, N).querySelectorAll('.input[data-port-key]').length, 0);
  assert.equal(nodeEl(ec, N).querySelectorAll('.output[data-port-key]').length, 0);
  assert.equal(nodeEl(ec, N).querySelectorAll('.input').length, 3);
  assert.equal(nodeEl(ec, N).querySelectorAll('.output').length, 3);

  assert.equal(events.changed.length, changedCountBeforeReject, 'no event on rejected calls');
  assert.equal(ec.querySelectorAll('svg.connection').length, svgCountBeforeReject, 'view unchanged after rejection');
  assert.deepEqual(portKeyOrder(ec, C, 'input'), ['c-in-c', 'c-in-a', 'c-in-d']);
  assert.deepEqual(portKeyOrder(ec, C, 'output'), ['c-out-c', 'c-out-a', 'c-out-d']);
  assert.deepEqual(E.getNodePorts(C).inputs.map((p) => p.key), ['c-in-c', 'c-in-a', 'c-in-d']);

  /* ---- Non-current module: model updates now, renders on switch ------ */
  E.addModule('branch-module');
  E.changeModule('branch-module');
  const M = E.addNode('module-node', 2, 2, 120, 120, 'mod-node', {}, '<span>module node</span>');
  E.addConnection(M, M, 'output_1', 'input_1');
  assert.ok(E.container.querySelector(
    'svg.connection.node_in_node-' + M + '.node_out_node-' + M + '.output_1.input_1'));
  E.changeModule('Home');
  assert.equal(E.container.querySelector('#node-' + M), null, 'other module is not rendered');

  const remoteCall = E.setNodePorts(M, {
    inputs: [
      { key: 'm-in-b', label: 'M 输入二' },
      { key: 'm-in-a', label: 'M 输入一' }
    ],
    outputs: [
      { key: 'm-out-b', label: 'M 输出二' },
      { key: 'm-out-a', label: 'M 输出一' }
    ]
  });
  assert.ok(remoteCall.ok, 'update of non-current module succeeds');
  assert.equal(E.container.querySelector('#node-' + M), null, 'still not rendered while module hidden');
  const MmRemote = E.getNodeFromId(M);
  assert.equal(MmRemote.inputs.input_1.key, 'm-in-b');
  assert.equal(MmRemote.inputs.input_2.key, 'm-in-a');
  assert.equal(MmRemote.outputs.output_1.key, 'm-out-b');
  assert.equal(MmRemote.outputs.output_2.key, 'm-out-a');
  assert.equal(events.changed.length, changedCountBeforeReject + 1);

  E.changeModule('branch-module');
  const mNode = E.container.querySelector('#node-' + M);
  assert.ok(mNode, 'module renders after switching to it');
  assert.deepEqual(portKeyOrder(E.container, M, 'input'), ['m-in-b', 'm-in-a']);
  assert.deepEqual(portKeyOrder(E.container, M, 'output'), ['m-out-b', 'm-out-a']);
  assert.deepEqual(portSerialOrder(E.container, M, 'input'), ['input_1', 'input_2']);
  assert.equal(mNode.querySelector('.input.input_1 .port-label').textContent, 'M 输入二');
  assert.ok(E.container.querySelector(
    'svg.connection.node_in_node-' + M + '.node_out_node-' + M + '.output_1.input_1'));

  // Keyed swap while the module is visible moves the self line to serial 2.
  assert.ok(E.setNodePorts(M, {
    inputs: [
      { key: 'm-in-a', label: 'M 输入一' },
      { key: 'm-in-b', label: 'M 输入二' }
    ],
    outputs: [
      { key: 'm-out-a', label: 'M 输出一' },
      { key: 'm-out-b', label: 'M 输出二' }
    ]
  }).ok);
  assert.ok(E.container.querySelector(
    'svg.connection.node_in_node-' + M + '.node_out_node-' + M + '.output_2.input_2'));
  assert.equal(E.container.querySelector(
    'svg.connection.node_in_node-' + M + '.node_out_node-' + M + '.output_1.input_1'), null);
  assert.deepEqual(E.getNodeFromId(M).outputs.output_2.connections, [{ node: String(M), output: 'input_2' }]);

  /* ---- Save / reopen preserves keyed identities and reroute --------- */
  E.changeModule('Home');
  const saved = E.export();
  const savedC = saved.drawflow.Home.data[String(C)];
  assert.equal(savedC.inputs.input_1.key, 'c-in-c');
  assert.equal(savedC.outputs.output_2.key, 'c-out-a');
  assert.equal(savedC.outputs.output_2.label, '<b>分支 A</b>');
  assert.ok(savedC.outputs.output_2.connections[0].points.length === 1);
  assert.equal(saved.drawflow['branch-module'].data[String(M)].inputs.input_1.key, 'm-in-a');
  assert.equal(saved.drawflow['branch-module'].data[String(M)].inputs.input_2.key, 'm-in-b');
  assert.equal(saved.drawflow['branch-module'].data[String(M)].outputs.output_2.key, 'm-out-b');

  E.import(saved);
  assert.equal(ec.querySelectorAll('svg.connection').length, 5, 'Home has 5 surviving lines after reopen');
  const reopenedC = E.getNodeFromId(C);
  assert.equal(reopenedC.inputs.input_1.key, 'c-in-c');
  assert.equal(reopenedC.outputs.output_2.key, 'c-out-a');
  assert.deepEqual(portKeyOrder(ec, C, 'input'), ['c-in-c', 'c-in-a', 'c-in-d']);
  assert.deepEqual(portKeyOrder(ec, C, 'output'), ['c-out-c', 'c-out-a', 'c-out-d']);
  assert.equal(
    ec.querySelector('#node-' + C + ' .output[data-port-key="c-out-a"] .port-label').textContent,
    '<b>分支 A</b>'
  );
  const reopenedReroute = connectionSvg(ec, C, D, 'output_2', 'input_3');
  assert.ok(reopenedReroute, 'rerouted line class restored after reopen');
  assert.ok(reopenedReroute.querySelector('.point'), 'reroute point restored from saved data');
  assert.equal(E.getNodeFromId(C).outputs.output_2.connections[0].points.length, 1);
  assert.ok(connectionSvg(ec, U, U, 'output_1', 'input_1'), 'surviving U self line restored');
  assert.equal(E.getNodeFromId(M).inputs.input_1.key, 'm-in-a', 'other module identity restored');
  assert.equal(E.getNodeFromId(M).inputs.input_2.key, 'm-in-b');
  assert.deepEqual(E.getNodeFromId(M).outputs.output_2.connections,
    [{ node: String(M), output: 'input_2' }], 'hidden module self-line endpoint restored');

  /* ---- Legacy data without keys still edits through the new API ------ */
  const E2Setup = createEditor(Drawflow, document);
  const E2 = E2Setup.editor;
  const ec2 = E2Setup.container;
  const legacyGraph = {
    drawflow: {
      Home: {
        data: {
          '1': {
            id: 1, name: 'legacy-src', data: {}, class: '', html: '<span>legacy source</span>',
            typenode: false,
            inputs: {},
            outputs: { output_1: { connections: [{ node: '2', output: 'input_1' }] } },
            pos_x: 30, pos_y: 30
          },
          '2': {
            id: 2, name: 'legacy-dst', data: {}, class: '', html: '<span>legacy target</span>',
            typenode: false,
            inputs: { input_1: { connections: [{ node: '1', input: 'output_1' }] } },
            outputs: {},
            pos_x: 320, pos_y: 30
          }
        }
      }
    }
  };
  E2.import(legacyGraph);
  assert.equal(ec2.querySelectorAll('svg.connection').length, 1);
  assert.ok(connectionSvg(ec2, '1', '2', 'output_1', 'input_1'));
  assert.equal(ec2.querySelector('#node-1 .output').getAttribute('data-port-key'), null);

  assert.ok(E2.setNodePorts('1', {
    inputs: [],
    outputs: [{ key: 'legacy-out', label: '旧出' }]
  }).ok);
  assert.ok(E2.setNodePorts('2', {
    inputs: [{ key: 'legacy-in', label: '旧入' }],
    outputs: []
  }).ok);
  assert.deepEqual(E2.getNodeFromId('1').outputs.output_1.connections, [{ node: '2', output: 'input_1' }]);
  assert.deepEqual(E2.getNodeFromId('2').inputs.input_1.connections, [{ node: '1', input: 'output_1' }]);
  assert.ok(connectionSvg(ec2, '1', '2', 'output_1', 'input_1'), 'legacy line ownership kept after key adoption');
  assert.equal(ec2.querySelector('#node-2 .input[data-port-key="legacy-in"] .port-label').textContent, '旧入');

  const L3 = E2.addNode('new-target', 1, 0, 520, 140, '', {}, '<span>new target</span>');
  dragConnect(
    window, ec2,
    ec2.querySelector('#node-1 .output[data-port-key="legacy-out"]'),
    portEl(ec2, L3, 'input', 1)
  );
  assert.equal(E2.getNodeFromId(L3).inputs.input_1.connections.length, 1);
  assert.ok(connectionSvg(ec2, '1', L3, 'output_1', 'input_1'));

  /* ---- Drag in flight across a port change: cancel, then retry -------- */
  const E3Setup = createEditor(Drawflow, document);
  const E3 = E3Setup.editor;
  const ec3 = E3Setup.container;
  const e3Events = recordEvents(E3);
  const P = E3.addNode('branch', 2, 2, 60, 80, '', {}, '<span>branch node</span>');
  const T = E3.addNode('target', 2, 2, 480, 80, '', {}, '<span>target node</span>');
  const Q = E3.addNode('other', 0, 1, 60, 340, '', {}, '<span>other node</span>');
  assert.ok(E3.setNodePorts(P, {
    inputs: [
      { key: 'p-in-1', label: 'P 入1' },
      { key: 'p-in-2', label: 'P 入2' }
    ],
    outputs: [
      { key: 'p-out-1', label: 'P 出1' },
      { key: 'p-out-2', label: 'P 出2' }
    ]
  }).ok);

  const pOut1AtDragStart = ec3.querySelector('#node-' + P + ' .output[data-port-key="p-out-1"]');
  dispatchEvent(pOut1AtDragStart, window, 'mousedown', { clientX: 40, clientY: 40 });
  assert.equal(E3.connection, true, 'temporary drag line is active');
  assert.ok(E3.connection_ele && ec3.contains(E3.connection_ele));
  const tempLine = E3.connection_ele;

  const changedBeforeMidDrag = e3Events.changed.length;
  const midDragCall = E3.setNodePorts(P, {
    inputs: [
      { key: 'p-in-1', label: 'P 入1' },
      { key: 'p-in-2', label: 'P 入2' }
    ],
    outputs: [
      { key: 'p-out-2', label: 'P 出2' },
      { key: 'p-out-1', label: 'P 出1' }
    ]
  });
  assert.ok(midDragCall.ok);
  assert.equal(e3Events.changed.length, changedBeforeMidDrag + 1);
  assert.equal(E3.connection, false, 'in-flight connection drag cancelled');
  assert.equal(E3.connection_ele, null, 'temporary line state cleared');
  assert.equal(ec3.contains(tempLine), false, 'temporary SVG removed');
  assert.ok(e3Events.canceled.length >= 1, 'connectionCancel notified');

  // The release after cancellation must not create a line on any old serial.
  const tIn1 = portEl(ec3, T, 'input', 1);
  dispatchEvent(tIn1, window, 'mouseup', { clientX: 320, clientY: 60 });
  assert.equal(e3Events.created.length, 0, 'canceled drag never commits a connection');
  assert.equal(ec3.querySelectorAll('svg.connection').length, 0);
  assert.equal(E3.getNodeFromId(P).outputs.output_2.connections.length, 0,
    'p-out-1 now occupies output_2 but no stale wire was attached');

  // Retry the drag from the renumbered keyed port through the DOM entry.
  const pOut1AfterSwap = ec3.querySelector('#node-' + P + ' .output[data-port-key="p-out-1"]');
  assert.equal(pOut1AfterSwap.classList[1], 'output_2');
  assert.equal(pOut1AfterSwap, pOut1AtDragStart, 'source port DOM reused across the swap');
  dragConnect(window, ec3, pOut1AfterSwap, tIn1);
  assert.equal(e3Events.created.length, 1, 'retried DOM drag creates exactly one connection');
  assert.ok(connectionSvg(ec3, P, T, 'output_2', 'input_1'),
    'retried line uses the new consecutive serial output_2');
  assert.deepEqual(E3.getNodeFromId(P).outputs.output_2.connections,
    [{ node: String(T), output: 'input_1' }]);
  assert.deepEqual(E3.getNodeFromId(T).inputs.input_1.connections,
    [{ node: String(P), input: 'output_2' }]);

  // Operations on another node are unaffected by the cancellation/reorder.
  const qOut1 = portEl(ec3, Q, 'output', 1);
  const tIn2 = portEl(ec3, T, 'input', 2);
  dragConnect(window, ec3, qOut1, tIn2);
  assert.equal(e3Events.created.length, 2);
  assert.ok(connectionSvg(ec3, Q, T, 'output_1', 'input_2'), 'other node drag still works normally');
  assert.equal(ec3.querySelectorAll('svg.connection').length, 2);

  // The dragged-from node's key order is exactly what the final DOM shows.
  assert.deepEqual(portKeyOrder(ec3, P, 'output'), ['p-out-2', 'p-out-1']);
  assert.deepEqual(portSerialOrder(ec3, P, 'output'), ['output_1', 'output_2']);
}

module.exports = { run };
