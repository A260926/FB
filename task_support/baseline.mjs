export function register({test,assert,createEditor,sendInput,sendComposition,fixture}){
 test('ordinary-input','ordinary input replaces all ranges and restores directions',()=>{
  const cm=createEditor();sendInput(cm,'X','insertText');
  assert.equal(cm.getValue(),'left X right\nmiddle X end\nlast X done');
  assert.equal(cm.listSelections().length,3);assert.equal(cm.doc.sel.primIndex,1);
  assert.equal(cm.historySize().undo,1);cm.undo();
  assert.equal(cm.getValue(),fixture.value);assert.deepEqual(cm.listSelections(),fixture.ranges);
  assert.equal(cm.doc.sel.primIndex,1);cm.redo();assert.equal(cm.getValue(),'left X right\nmiddle X end\nlast X done');
 });
 test('composition-path','real textarea composition listeners and candidate difference polling',()=>{
  const cm=createEditor('abc',[{anchor:{line:0,ch:1},head:{line:0,ch:2}}],0);
  sendComposition(cm,'compositionstart');assert.ok(cm.display.input.composing);
  sendInput(cm,'zhong');assert.equal(cm.getValue(),'azhongc');
  sendInput(cm,'中');assert.equal(cm.getValue(),'a中c');
  sendComposition(cm,'compositionend','中');assert.equal(cm.getValue(),'a中c');
  assert.equal(cm.display.input.composing,null);
  assert.equal(cm.getAllMarks().filter(m=>m.className==='CodeMirror-composing').length,0);
 });
 test('history','one composition can undo/redo via real Doc history',()=>{
  const cm=createEditor('abc',[{anchor:{line:0,ch:1},head:{line:0,ch:2}}],0);
  sendComposition(cm,'compositionstart');sendInput(cm,'n');sendInput(cm,'你');sendComposition(cm,'compositionend','你');
  assert.equal(cm.historySize().undo,1);cm.undo();assert.equal(cm.getValue(),'abc');
  assert.deepEqual(cm.listSelections(),[{anchor:{line:0,ch:1},head:{line:0,ch:2}}]);
  cm.redo();assert.equal(cm.getValue(),'a你c');
 });
 test('beforechange-path','default input keeps existing per-range beforeChange filtering',()=>{
  const cm=createEditor();const seen=[];
  cm.on('beforeChange',(_cm,change)=>{seen.push({line:change.from.line,value:cm.getValue()});if(change.from.line===1)change.cancel();else change.update(null,null,[change.from.line===2?'R':'LONG'])});
  sendInput(cm,'Q','insertText');
  assert.equal(cm.getValue(),'left LONG right\nmiddle bb end\nlast R done');
  assert.equal(seen.length,3);assert.equal(seen[0].line,2);
  assert.ok(seen[1].value.endsWith('last R done'));
 });

}
