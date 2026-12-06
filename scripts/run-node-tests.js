'use strict';

// Headless fallback harness for environments where the Electron-based
// tape-run browser cannot be installed (e.g. no network access to the
// Electron release host). It wires jsdom into the globals and stubs
// elementFromPoint, which jsdom does not implement. The canonical suite still
// runs through `npm test` (browserify test/*.js | tape-run) in a real browser.
//
// jsdom is not part of the project's dependency manifest; provide it yourself
// and point NODE_PATH at a directory that contains the jsdom install, e.g.
//   npm install --prefix /tmp/jsdom-tools jsdom
//   NODE_PATH=/tmp/jsdom-tools/node_modules node scripts/run-node-tests.js

var fs = require('fs');
var path = require('path');
var JSDOM;
try {
  JSDOM = require('jsdom').JSDOM;
} catch (err) {
  console.error('jsdom is required for the headless harness. Install dev dependencies,');
  console.error('or run with NODE_PATH pointing at a jsdom install. Original error:');
  console.error(err.message);
  process.exit(1);
}

var dom = new JSDOM('<!doctype html><html><body></body></html>', {
  pretendToBeVisual: true
});
var window = dom.window;

global.window = window;
global.document = window.document;
global.HTMLElement = window.HTMLElement;
global.Event = window.Event;
global.Node = window.Node;
global.getComputedStyle = window.getComputedStyle;
// crossvent picks its addEventListener implementation at require time
global.addEventListener = window.addEventListener.bind(window);
global.removeEventListener = window.removeEventListener.bind(window);
if (!global.navigator) {
  global.navigator = window.navigator;
}

var hitElement = null;
window.document.elementFromPoint = function () {
  return hitElement || window.document.body;
};
window.__setHitElement = function (el) {
  hitElement = el;
};

var test = require('tape');
var testDir = path.join(__dirname, '..', 'test');
fs.readdirSync(testDir)
  .filter(function (file) { return /\.js$/.test(file); })
  .forEach(function (file) {
    require(path.join(testDir, file));
  });

test.onFinish(function () {
  var failures = test._harness && test._harness._results && test._harness._results.fail;
  process.exit(failures ? 1 : 0);
});
