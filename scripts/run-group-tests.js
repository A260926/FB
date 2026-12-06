// Headless harness that runs only test/group.js. See run-node-tests.js for the
// jsdom / NODE_PATH setup notes.
'use strict';
var path = require('path');
var JSDOM;
try {
  JSDOM = require('jsdom').JSDOM;
} catch (err) {
  console.error('jsdom is required for the headless harness. See scripts/run-node-tests.js.');
  console.error(err.message);
  process.exit(1);
}

var dom = new JSDOM('<!doctype html><html><body></body></html>', { pretendToBeVisual: true });
var window = dom.window;
global.window = window;
global.document = window.document;
global.HTMLElement = window.HTMLElement;
global.Event = window.Event;
global.Node = window.Node;
global.getComputedStyle = window.getComputedStyle;
global.addEventListener = window.addEventListener.bind(window);
global.removeEventListener = window.removeEventListener.bind(window);
if (!global.navigator) { global.navigator = window.navigator; }
var hitElement = null;
window.document.elementFromPoint = function () { return hitElement || window.document.body; };
window.__setHitElement = function (el) { hitElement = el; };

var test = require('tape');
require(path.join(__dirname, '..', 'test', 'group.js'));
test.onFinish(function () {
  var failures = test._harness && test._harness._results && test._harness._results.fail;
  process.exit(failures ? 1 : 0);
});
