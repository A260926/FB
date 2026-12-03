'use strict';
const fs = require('node:fs');
const path = require('node:path');
const {JSDOM} = require('./tools/node_modules/jsdom');
function createEnv() {
  const dom = new JSDOM('<!doctype html><html><body></body></html>', {
    pretendToBeVisual: true, runScripts: 'outside-only', url: 'https://editor.invalid/'
  });
  const w = dom.window;
  // jsdom has no layout engine. Only these measurement methods are supplied.
  const rect = () => ({left: 0, top: 0, right: 0, bottom: 0, width: 0, height: 0});
  w.Range.prototype.getBoundingClientRect = rect;
  w.Range.prototype.getClientRects = () => [];
  w.scrollTo = () => {};
  w.eval(fs.readFileSync(path.join(__dirname, '../lib/codemirror.js'), 'utf8'));
  return {window: w, CodeMirror: w.CodeMirror, close: () => w.close()};
}
module.exports = {createEnv};
