import Diagram from '../../lib/Diagram.js';

import diagramCss from '../../assets/diagram-js.css';

import modelingModule from '../../lib/features/modeling/index.js';
import interactionEventsModule from '../../lib/features/interaction-events/index.js';
import selectionModule from '../../lib/features/selection/index.js';
import moveModule from '../../lib/features/move/index.js';
import connectModule from '../../lib/features/connect/index.js';
import bendpointsModule from '../../lib/features/bendpoints/index.js';
import outlineModule from '../../lib/features/outline/index.js';
import editorActionsModule from '../../lib/features/editor-actions/index.js';
import keyboardModule from '../../lib/features/keyboard/index.js';

const style = document.createElement('style');
style.textContent = diagramCss;
document.head.appendChild(style);

const diagram = new Diagram({
  canvas: {
    container: '#canvas'
  },
  modules: [
    modelingModule,
    interactionEventsModule,
    selectionModule,
    moveModule,
    connectModule,
    bendpointsModule,
    outlineModule,
    editorActionsModule,
    keyboardModule
  ]
});

const elementFactory = diagram.get('elementFactory'),
      canvas = diagram.get('canvas'),
      modeling = diagram.get('modeling'),
      commandStack = diagram.get('commandStack'),
      collapseProxy = diagram.get('collapseProxy'),
      selection = diagram.get('selection'),
      eventBus = diagram.get('eventBus');

// model: nested groups with real nodes and cross-group connections
const root = elementFactory.createRoot({ id: 'root' });

canvas.setRootElement(root);

const outer = elementFactory.createShape({
  id: 'outer',
  x: 100, y: 100, width: 320, height: 320,
  isFrame: true
});
canvas.addShape(outer, root);

const inner = elementFactory.createShape({
  id: 'inner',
  x: 130, y: 130, width: 220, height: 220,
  isFrame: true
});
canvas.addShape(inner, outer);

const a = elementFactory.createShape({
  id: 'a',
  x: 160, y: 160, width: 60, height: 60
});
canvas.addShape(a, inner);

const a2 = elementFactory.createShape({
  id: 'a2',
  x: 260, y: 260, width: 50, height: 50
});
canvas.addShape(a2, inner);

const b = elementFactory.createShape({
  id: 'b',
  x: 540, y: 160, width: 60, height: 60
});
canvas.addShape(b, root);

const g2 = elementFactory.createShape({
  id: 'g2',
  x: 540, y: 320, width: 220, height: 220,
  isFrame: true
});
canvas.addShape(g2, root);

const c = elementFactory.createShape({
  id: 'c',
  x: 590, y: 380, width: 60, height: 60
});
canvas.addShape(c, g2);

// external edge a -> b, parented on the root
const external = elementFactory.createConnection({
  id: 'external',
  source: a,
  target: b,
  waypoints: [
    { x: 190, y: 190 },
    { x: 420, y: 190 },
    { x: 570, y: 190 }
  ]
});
canvas.addConnection(external, root);

// fully internal edge
const internal = elementFactory.createConnection({
  id: 'internal',
  source: a,
  target: a2,
  waypoints: [
    { x: 220, y: 190 },
    { x: 285, y: 285 }
  ]
});
canvas.addConnection(internal, outer);

// edge between two groups
const between = elementFactory.createConnection({
  id: 'between',
  source: a,
  target: c,
  waypoints: [
    { x: 190, y: 220 },
    { x: 620, y: 410 }
  ]
});
canvas.addConnection(between, root);

// external label on the internal edge
const label = elementFactory.createLabel({
  id: 'internalLabel',
  x: 230, y: 235, width: 80, height: 24,
  labelTarget: internal
});
canvas.addShape(label, outer);

selection.select(external);

// live readout of model vs. display state
const readout = document.getElementById('readout');

function renderReadout() {
  const lines = [
    'model endpoints (never rewritten):',
    '  external: ' + external.source.id + ' -> ' + external.target.id,
    '  between:  ' + between.source.id + ' -> ' + between.target.id,
    '',
    'display proxies:',
    describe(external),
    describe(between),
    describe(internal)
  ];

  readout.textContent = lines.join('\n');
}

function describe(connection) {
  const display = collapseProxy.getDisplay(connection);

  if (!display) {
    return connection.id + ': shown unchanged';
  }

  if (display.hidden) {
    return connection.id + ': hidden (both ends inside ' + display.source.id + ')';
  }

  const source = display.source ? display.source.id : 'real',
        target = display.target ? display.target.id : 'real',
        first = display.waypoints[0],
        last = display.waypoints[display.waypoints.length - 1];

  return connection.id + ': ' + source + ' (' +
    Math.round(first.x) + ',' + Math.round(first.y) + ') -> ' +
    target + ' (' + Math.round(last.x) + ',' + Math.round(last.y) + ')';
}

eventBus.on('elements.changed', renderReadout);
renderReadout();

// toolbar actions
function toggle(shape) {
  modeling.toggleCollapse(shape);
}

function byId(id) {
  return diagram.get('elementRegistry').get(id);
}

document.getElementById('toggleOuter').addEventListener('click', () => {
  toggle(byId('outer'));
});

document.getElementById('toggleInner').addEventListener('click', () => {
  toggle(byId('inner'));
});

document.getElementById('toggleG2').addEventListener('click', () => {
  toggle(byId('g2'));
});

document.getElementById('undo').addEventListener('click', () => {
  commandStack.undo();
});

document.getElementById('redo').addEventListener('click', () => {
  commandStack.redo();
});

document.getElementById('moveOuter').addEventListener('click', () => {
  modeling.moveElements([ byId('outer') ], { x: 30, y: 20 });
});

// reconnect to an explicitly chosen real inner node (never the group)
document.getElementById('reconnectReal').addEventListener('click', () => {
  modeling.reconnectEnd(external, byId('a2'), { x: 285, y: 285 });
});

// delete the hidden inner endpoint, then restore it via undo
document.getElementById('deleteInner').addEventListener('click', () => {
  modeling.removeShape(byId('a'));
});
