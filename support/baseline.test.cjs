const {test} = require('node:test');
const assert = require('node:assert/strict');
const {L, H, createHeadlessEditor} = require('./runtime.cjs');
const {$getRoot, $createParagraphNode, $createTextNode, $getNodeByKey,
  $getSelection, $createRangeSelection, $setSelection, UNDO_COMMAND, REDO_COMMAND} = L;
function fixture() {
  const editor = createHeadlessEditor({namespace:'move-baseline', onError:e=>{throw e;}});
  const keys = {};
  editor.update(()=>{
    const a=$createParagraphNode(), b=$createParagraphNode();
    const x=$createTextNode('AA').toggleFormat('bold'), y=$createTextNode('BB').toggleFormat('italic');
    const z=$createTextNode('CC').toggleFormat('code');
    a.append(x,y); b.append(z); $getRoot().append(a,b);
    Object.assign(keys,{a:a.getKey(), b:b.getKey(), x:x.getKey(), y:y.getKey(), z:z.getKey()});
    x.select(1,1);
  },{discrete:true});
  return {editor,keys};
}
function inspect(editor) {
  return editor.getEditorState().read(()=>{
    const s=$getSelection();
    return {tree:$getRoot().getChildren().map(p=>p.getChildren().map(n=>n.getTextContent())),
      anchor:{key:s.anchor.key,offset:s.anchor.offset,type:s.anchor.type},
      focus:{key:s.focus.key,offset:s.focus.offset,type:s.focus.type}};
  });
}
test('real node insertion preserves a text endpoint and identity',()=>{
  const {editor,keys:k}=fixture();
  editor.update(()=>{$getNodeByKey(k.z).insertAfter($getNodeByKey(k.x));},{discrete:true});
  const s=inspect(editor);
  assert.deepEqual(s.tree,[['BB'],['CC','AA']]);
  assert.deepEqual(s.anchor,{key:k.x,offset:1,type:'text'});
  console.log('TEXT_MOVE_OK tree=BB|CC,AA offset=1');
});
test('registered upstream history restores tree and selection',async()=>{
  const {editor,keys:k}=fixture();
  const history=H.createEmptyHistoryState();
  const unregister=H.registerHistory(editor,history,1000);
  editor.update(()=>{$getNodeByKey(k.y).select(1,1);},{discrete:true,tag:'history-push'});
  const before=inspect(editor);
  editor.update(()=>{$getNodeByKey(k.z).insertAfter($getNodeByKey(k.y));},{discrete:true,tag:'history-push'});
  const after=inspect(editor);
  assert.deepEqual(after.tree,[['AA'],['CC','BB']]);
  assert.equal(editor.dispatchCommand(UNDO_COMMAND,undefined),true);
  await new Promise(resolve=>setImmediate(resolve));
  assert.deepEqual(inspect(editor),before);
  assert.equal(editor.dispatchCommand(REDO_COMMAND,undefined),true);
  await new Promise(resolve=>setImmediate(resolve));
  assert.deepEqual(inspect(editor),after);
  unregister();
  console.log('HISTORY_MOVE_OK undo=before redo=after');
});
module.exports={fixture,inspect};
