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
const snippet = '${1:$TM_SELECTED_TEXT} => ${1/(.*)/\\U$1/} $0';
const single = editor('alpha'); single.selection.setRange(new Range(0,0,0,5));
sm.insertSnippet(single, snippet); single.execCommand('insertstring','ok');
assert.equal(single.getValue(), 'ok => OK ');
console.log('NORMAL single-instance transform=ok => OK; fields=2'); cleanup(single);
const e = editor('alpha\nbeta'); e.selection.setRange(new Range(0,0,0,5));
e.multiSelect.addRange(new Range(1,0,1,4));
sm.insertSnippet(e,snippet);
assert.equal(e.getValue(),'alpha => ALPHA \nbeta => BETA ');
assert.equal(e.selection.getAllRanges().length,2);
console.log('NORMAL initial instances=2; selected ranges=2');
e.onPaste('x\nyyyy');
const actual = e.getValue();
assert.equal(actual,'x => X \nyyyy => X ');
assert.notEqual(actual,'x => X \nyyyy => YYYY ');
console.log('WITNESS actual='+JSON.stringify(actual));
console.log('WITNESS wanted='+JSON.stringify('x => X \nyyyy => YYYY '));
assert.equal(e.tabstopManager.selectedTabstop.length,4);
console.log('NORMAL active tabstop ranges=4; per-instance transform gap confirmed'); cleanup(e);
