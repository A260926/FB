import {EditorState,EditorView,DOMSerializer,Transform} from './deps.mjs';
import {schema} from './schema.mjs';
import {ReviewStore} from './review-store.mjs';
export function mountEditor(host, initialDoc) {
  const store = new ReviewStore(initialDoc);
  const view = new EditorView(host.querySelector('#editor'), {
    state:EditorState.create({schema,doc:initialDoc}),
    dispatchTransaction(tr) {
      if (tr.docChanged) store.apply(tr, host.querySelector('#author').value);
      view.updateState(view.state.apply(tr));
      render();
    }
  });
  const serialize = (target, doc) => {
    target.replaceChildren(DOMSerializer.fromSchema(schema).serializeFragment(doc.content));
  };
  function render() {
    const s = store.snapshot();
    host.querySelector('#revision').textContent = String(s.revision);
    serialize(host.querySelector('#base'),s.baseDoc);
    const list = host.querySelector('#changes');
    list.replaceChildren();
    for (const [index,ch] of s.changes.changes.entries()) {
      const row = document.createElement('li');
      row.dataset.index = String(index);
      row.textContent = `A[${ch.fromA},${ch.toA}) B[${ch.fromB},${ch.toB}) · ${ch.inserted.concat(ch.deleted).map(s=>s.data).join('/')}`;
      list.append(row);
    }
  }
  host.querySelector('#insert').onclick = () => {
    view.dispatch(view.state.tr.insertText('新增',1));
    view.focus();
  };
  host.querySelector('#delete').onclick = () => {
    const s = view.state;
    if (s.doc.firstChild.content.size >= 4) view.dispatch(s.tr.delete(3,5));
    view.focus();
  };
  host.querySelector('#wrap').onclick = () => {
    const tr = view.state.tr;
    const range = tr.doc.resolve(1).blockRange(tr.doc.resolve(tr.doc.firstChild.nodeSize-1));
    if (range) view.dispatch(tr.wrap(range,[{type:schema.nodes.blockquote}]));
    view.focus();
  };
  render();
  return {store,view,render};
}
