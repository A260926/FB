'use strict';

var fs = require('fs');
var path = require('path');
var JSDOM = require('jsdom').JSDOM;
var bundle = fs.readFileSync(path.join(__dirname, '..', 'dist', 'dragula.js'), 'utf8');
var dom = new JSDOM('<!doctype html><html><body></body></html>', { runScripts: 'outside-only' });
var win = dom.window;
win.eval(bundle);
if (typeof win.dragula !== 'function') {
  throw new Error('standalone dragula global missing');
}
win.document.body.innerHTML = '<div id="a"><div id="x">x</div></div><div id="b"></div>';
var drake = win.dragula([win.document.getElementById('a'), win.document.getElementById('b')], { copyOnAlt: true });
if (drake.dragging !== false) {
  throw new Error('drake should start idle');
}
drake.start(win.document.getElementById('x'));
if (drake.dragging !== true) {
  throw new Error('drake should be dragging after start');
}
console.log('BUNDLE_SMOKE_OK copyOnAlt=' + drake.dragging);
win.close();
