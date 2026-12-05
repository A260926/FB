'use strict';
const assert = require('node:assert/strict');
require('../src/test/mockdom');
const {Editor} = require('../src/editor');
const {MockRenderer} = require('../src/test/mockrenderer');
const {Range} = require('../src/range');
require('../src/multi_select');
const sm = require('../src/snippets').snippetManager;
function editor(value) {
 const e = new Editor(new MockRenderer()); e.setValue(value, -1); return e;
}
function cleanup(e) {
 if(e.tabstopManager) e.tabstopManager.detach();
 e.session.destroy();
}
for (const snippet of ['${1:$TM_SELECTED_TEXT} => ${1/(.*)/\\U$1/} $0', '${1:$TM_SELECTED_TEXT}/$1 => ${1/(.*)/\\U$1/} $0']) {
 const e=editor('alpha\nbeta');e.selection.setRange(new Range(0,0,0,5));e.multiSelect.addRange(new Range(1,0,1,4));
 sm.insertSnippet(e,snippet);e.onPaste('x\nyyyy');
 const repeated=snippet.includes('/$1');
 assert.equal(e.getValue(),repeated?'x/x => X \nyyyy/yyyy => YYYY ':'x => X \nyyyy => YYYY ');
 cleanup(e);
}
console.log('PRODUCTION_SMOKE instance transforms and repeated fields pass');
