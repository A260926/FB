'use strict';
const assert = require('node:assert/strict');
const {createEnv} = require('./dom-env.cjs');
const env = createEnv(), {window: w, CodeMirror: CM} = env;
let passed = 0;
function eq(actual, expected) { assert.deepEqual(JSON.parse(JSON.stringify(actual)), expected); ++passed; }
function editor(value) { const host=w.document.createElement('div'); w.document.body.appendChild(host); return CM(host,{value, inputStyle:'textarea'}); }
try {
  const cm=editor('one\ntwo\nthree');
  cm.setSelections([{anchor:CM.Pos(0,0),head:CM.Pos(0,3)},{anchor:CM.Pos(1,0),head:CM.Pos(1,3)}],1);
  cm.clearHistory();
  cm.replaceSelections(['ONE','TWO'],'around','baseline');
  eq(cm.getValue(),'ONE\nTWO\nthree');
  eq(Array.from(cm.getSelections()),['ONE','TWO']);
  eq(cm.historySize(),{undo:1,redo:0});
  cm.undo(); eq(cm.getValue(),'one\ntwo\nthree');
  eq(Array.from(cm.getSelections()),['one','two']);
  cm.redo(); eq(cm.getValue(),'ONE\nTWO\nthree');
  const bookmark=cm.setBookmark(CM.Pos(2,0),{insertLeft:true});
  cm.replaceRange('!\n',CM.Pos(0,0),CM.Pos(0,0),'baseline-prefix');
  eq({line:bookmark.find().line,ch:bookmark.find().ch},{line:3,ch:0});
  const old=cm.getDoc(), next=new CM.Doc('other file');
  eq(cm.swapDoc(next)===old,true); eq(cm.getValue(),'other file');
  old.replaceRange('!',CM.Pos(1,0)); eq(cm.getValue(),'other file');
  cm.swapDoc(old); eq(cm.getValue(),'!\n!ONE\nTWO\nthree');
  console.log('NORMAL_EDIT_HISTORY_SWAP_OK assertions='+passed);
  const ime=editor('aa\nBB\ncc'); ime.setCursor(1,1); ime.clearHistory(); ime.focus();
  const te=ime.getInputField();
  te.dispatchEvent(new w.CompositionEvent('compositionstart',{bubbles:true,data:''}));
  te.value='z'; te.setSelectionRange(1,1); te.dispatchEvent(new w.Event('input',{bubbles:true}));
  eq(ime.getValue(),'aa\nBzB\ncc');
  te.value='中'; te.setSelectionRange(1,1); te.dispatchEvent(new w.Event('input',{bubbles:true}));
  eq(ime.getValue(),'aa\nB中B\ncc');
  te.dispatchEvent(new w.CompositionEvent('compositionend',{bubbles:true,data:'中'}));
  eq(ime.getValue(),'aa\nB中B\ncc'); eq(ime.display.input.composing,null);
  eq(ime.historySize(),{undo:1,redo:0});
  ime.undo(); eq(ime.getValue(),'aa\nBB\ncc');
  ime.redo(); eq(ime.getValue(),'aa\nB中B\ncc');
  console.log('UPSTREAM_TEXTAREA_COMPOSITION_OK');
  console.log('BASELINE_ASSERTIONS='+passed);
} finally { env.close(); }
