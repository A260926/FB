async function taskRun({check, tick, navigate, edit}) {
  const w=$tw.wiki;
  check(w.getTiddlerText('Guide#v1')==='recovered guide','legacy title containing # restored');
  check(!w.tiddlerExists('Gone'),'legacy deletion replayed');
  const draft=w.findDraft('Plan');
  check(draft==="Draft of 'Plan'" && w.getTiddlerText(draft)==='unfinished edit','unfinished draft restored separately');
  check(w.getTiddlerText('Plan')==='original plan','draft did not save itself');
  navigate('tm-edit-tiddler','Plan',true);
  check(w.getTiddlerList('$:/StoryList')[0]===draft,'Navigator reopened the existing draft in story');
  edit(draft,'continued in DOM');
  check(w.getTiddlerText(draft)==='continued in DOM','real edit-text input updated draft');
  navigate('tm-save-tiddler',draft,true);
  await tick();
  check(w.getTiddlerText('Plan final')==='continued in DOM' && !w.tiddlerExists('Plan') && !w.tiddlerExists(draft),'Navigator renamed and saved restored draft');
  const saved=JSON.parse(localStorage.getItem('tw5#'+location.pathname+'#Plan final'));
  check(saved.text==='continued in DOM','startup change listener persisted actual saved note');
  navigate('tm-edit-tiddler','Guide#v1',true);
  const d2=w.findDraft('Guide#v1');edit(d2,'discard this');
  navigate('tm-cancel-tiddler',d2,true);await tick();
  check(w.getTiddlerText('Guide#v1')==='recovered guide' && !w.tiddlerExists(d2),'Navigator cancel kept base and retired draft');
  return {marker:'TW_RECOVERY_BASELINE',draft,final:w.getTiddlerText('Plan final'),dom:true};
}
